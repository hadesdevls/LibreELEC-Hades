// LibreELEC Hades installer for Windows: the tests of going back to the version before (part of --selftest), and the screenshots of its page. What it
// writes is for whoever works on the program: in English.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Windows.Forms;

namespace Hades.Installer
{
    static partial class SelfTest
    {
        static void GoingBack(string directory)
        {
            BackWrites();
            BackCuts();
            BackReads();
            BackChecks();
            BackInTheWindow();
            BackPages();
        }

        // The record that the init leaves (hades_trial_open)
        static string BackRecord(string version, string kernel = "0123456789abcdef0123456789abcdef", string system = "fedcba9876543210fedcba9876543210")
        {
            return "hades-update-journal 2\nKERNEL " + kernel + "\nSYSTEM " + system + "\nKERNEL-COPY " + kernel + "\nRELEASE LibreELEC Hades " + version + "\nTRIAL failed\nVERSION " + version +
                   "\nSERIAL 30199\nNEW-VERSION 3.1\nNEW-SERIAL 30200\n";
        }

        static int BackDo(KeyDisk disk, bool put) { return GoBack.On(disk, disk.P.Length, put, KeyNow, disk.Flush); }
        static string BackOthers(byte[] p) { return string.Join(";", KeyOthers(p).Split(';').Where(f => !f.StartsWith("go-back", StringComparison.OrdinalIgnoreCase)).ToArray()); }

        // A partition with files that somebody made by hand to ask for it: with a long name, in capitals, an empty folder; and a folder with something in it, which is no request
        static byte[] BackByHand(bool full = false)
        {
            var disk = new KeyDisk(Gunzip(KeyVectors.BootUsed));
            Fat16 fat = disk.Fat;
            int root = (int)fat.RootAt, table = (int)fat.FatAt, size = fat.FatSectors * S, e = 0, free = 2;
            while (disk.P[root + e * 32] != 0) ++e;
            Func<int> cluster = delegate
            {
                while (Fat16.U16(disk.P, table + 2 * free) != 0) ++free;
                for (int copy = 0; copy < 2; ++copy) disk.P[table + copy * size + 2 * free] = disk.P[table + copy * size + 2 * free + 1] = 0xFF;
                return free;
            };
            Action<int, int, int, byte> entry = delegate(int at, int first, int bytes, byte attr)
            {
                disk.P[root + at * 32 + 11] = attr;
                BitConverter.GetBytes((ushort)first).CopyTo(disk.P, root + at * 32 + 26);
                Put32(disk.P, root + at * 32 + 28, (uint)bytes);
            };
            if (!full)
            {
                e = LongEntry(disk.P, root, e, "go-back please.txt.txt", "GO-BAC~1TXT");
                int c = cluster();
                Encoding.ASCII.GetBytes("go back, please").CopyTo(disk.P, (int)fat.ClusterAt(c));
                entry(e++, c, 15, 0x20);
                Entry(disk.P, root, e, "GO-BACK    ", 0x20);
                entry(e++, 0, 0, 0x20);
            }
            e = LongEntry(disk.P, root, e, full ? "Go-Back to school" : "Go-back", full ? "GO-BAC~3   " : "GO-BAC~2   ");
            int f = cluster(), at0 = (int)fat.ClusterAt(f);
            ShortEntry(".          ", 0x10, 0, 0).CopyTo(disk.P, at0);
            ShortEntry("..         ", 0x10, 0, 0).CopyTo(disk.P, at0 + 32);
            if (full) FileEntry("HOMEWORKTXT", 0, 0, 0).CopyTo(disk.P, at0 + 64);
            entry(e++, f, 0, 0x10);
            return disk.P;
        }

        static void BackWrites()
        {
            byte[] boot = Gunzip(KeyVectors.Boot), hand = BackByHand(), school = BackByHand(true);
            Check("back: what asks for it: any file whose name starts so, and an empty folder; not a folder with something in it",
                  GoBack.Asked(new KeyDisk(boot).Fat).Count == 0 && GoBack.Asked(new KeyDisk(hand).Fat).Count == 3 && GoBack.Asked(new KeyDisk(school).Fat).Count == 0);
            var asked = new KeyDisk(boot);
            BackDo(asked, true);
            var said = new List<string>();
            foreach (var c in new[] { new { Name = "the note goes in", From = boot, Put = true }, new { Name = "... next to a folder of somebody", From = school, Put = true },
                                      new { Name = "taken off", From = asked.P, Put = false }, new { Name = "those that somebody made by hand, taken off", From = hand, Put = false } })
            {
                List<Patch> steps = KeyChange.OfGoBack(new KeyDisk(c.From).Reader, c.From.Length, c.Put, KeyNow);
                var all = new MemoryStream();
                foreach (Patch p in steps) { all.Write(BitConverter.GetBytes(p.Offset), 0, 8); all.Write(p.Bytes, 0, p.Bytes.Length); }
                said.Add(steps.Count + " " + Sha(all.ToArray(), 0, (int)all.Length).ToLowerInvariant());
                var disk = new KeyDisk(c.From);
                int writes = BackDo(disk, c.Put);
                var changed = new HashSet<long>();
                for (int i = 0; i < disk.P.Length; ++i) if (disk.P[i] != c.From[i]) changed.Add(i / S * S);
                Check("back: " + c.Name + ": " + writes + " sectors, each flushed, no other byte changes, every other file is the same and no space is lost", writes == steps.Count && disk.Flushed == writes &&
                      changed.IsSubsetOf(disk.Writes) && changed.Count > 0 && BackOthers(disk.P) == BackOthers(c.From) && KeyLost(disk.P) == (c.From == school ? KeyLost(school) : 0) &&
                      GoBack.Asked(disk.Fat).Count > 0 == c.Put);
            }
            Check("back: the note is a file that any system shows, and says what it is", KeyOthers(asked.P).Contains("GO-BACK.TXT " + GoBack.Text.Length + " ") &&
                  Encoding.ASCII.GetString(asked.P).Contains("LibreELEC Hades: go back to the version before"));
            Check("back: one that is there already is not written again", BackDo(new KeyDisk(asked.P), true) == 0 && BackDo(new KeyDisk(hand), true) == 0 && BackDo(new KeyDisk(boot), false) == 0);
            Check("back: the same bytes in the same order as the installer for Linux" + (string.Join("|", said.ToArray()) == BackSteps ? "" : ": " + string.Join("|", said.ToArray())),
                  string.Join("|", said.ToArray()) == BackSteps);
        }

        // (phone_key_test.py has the same line)
        const string BackSteps = "4 7052f001d9697d1d56156c063e2c1e44e934c33e95fd3810a2728aacc7687a8d|4 0965de77c40fecd7d5ea55a63059f13be502e1b3297bbd4eea0c36be54e62bc8|" +
                                 "4 202ad1981bc46956d34b42179118d6152437203124cbafc511a1daf5ca597843|9 5c33af18ad28f3d8af611f9e6987d3082749fda0b6ce377bf710aa156eefd193";

        static void BackCuts()
        {
            string wrong = "";
            int cuts = 0;
            byte[] boot = Gunzip(KeyVectors.Boot);
            var asked = new KeyDisk(boot);
            BackDo(asked, true);
            foreach (var c in new[] { new { From = boot, Put = true }, new { From = asked.P, Put = false }, new { From = BackByHand(), Put = false } })
            {
                int writes = BackDo(new KeyDisk(c.From), c.Put);
                for (int at = 0; at < writes; ++at, ++cuts)
                {
                    var disk = new KeyDisk(c.From) { StopsAt = at };
                    if (!Throws(delegate { BackDo(disk, c.Put); })) wrong += " " + at + ": nothing said;";
                    if (disk.Fat == null || BackOthers(disk.P) != BackOthers(c.From) || BackOthers(disk.P).Contains("?") || GoBack.Asked(disk.Fat).Any(e => e.First != 0 && disk.Fat.Chain(e.First, 9) == null)) { wrong += " " + at + ": something else changed;"; continue; }
                    disk.StopsAt = int.MaxValue;
                    BackDo(disk, c.Put);
                    if (GoBack.Asked(disk.Fat).Count > 0 != c.Put || BackOthers(disk.P) != BackOthers(c.From) || KeyLost(disk.P) < 0 || KeyLost(disk.P) > 1) wrong += " " + at + ": again;";
                }
            }
            Check("back: cut at each of its writes (" + cuts + "), the partition is whole, and again it is done" + (wrong.Length > 0 ? "; NOT:" + wrong : ""), wrong == "" && cuts > 10);
            var loses = new KeyDisk(boot) { LosesFrom = 2 };
            Check("back: a drive that does not keep what is written: it is said", Throws(delegate { BackDo(loses, true); }));
        }

        static GoBack BackOf(MadeDrive d, byte[] storage)
        {
            byte[] image = d.Make();
            var system = new byte[P1Size * S];
            Buffer.BlockCopy(image, (int)(P1 * S), system, 0, system.Length);
            return GoBack.Of(new KeyDisk(system), system.Length, new KeyDisk(storage), storage.Length);
        }

        static void BackReads()
        {
            byte[] before = Gunzip(KeyVectors.StorageBefore), without = Gunzip(KeyVectors.Storage);
            const string version = "{0} 3000200 3.1\r\n";
            GoBack b = BackOf(new MadeDrive { Version = version, Kept = BackRecord("3.0.1") }, before);
            Check("back: a drive says the version that it has and the one that it keeps", b.Now == "3.1" && b.Before == "3.0.1" && !b.Waiting);
            b = BackOf(new MadeDrive { Version = version, Kept = BackRecord("3.0"), Trial = BackRecord("3.0.1").Replace("\n", "\r\n") }, before);
            Check("back: ... and of one that is on trial, the one of its own record, as Hades does", b.Before == "3.0.1");
            b = BackOf(new MadeDrive { Kept = BackRecord("3.0.1"), Note = "go" }, before);
            Check("back: ... that it was asked for, and a drive that does not say its own", b.Waiting && b.Before == "3.0.1" && b.Now == null);
            Check("back: with the record and without the copy, none is kept", BackOf(new MadeDrive { Kept = BackRecord("3.0.1") }, without).Before == null);
            Check("back: ... nor with the copy and without a record, or with one that is not whole", BackOf(new MadeDrive(), before).Before == null &&
                  BackOf(new MadeDrive { Kept = BackRecord("3.0.1", "x", "y") }, before).Before == null && BackOf(new MadeDrive { Kept = BackRecord("3.0.1").Replace("\nVERSION ", "\nVERSIONS ") }, before).Before == null);
            Check("back: of an encrypted storage, or one that cannot be read, what the boot partition says counts",
                  BackOf(new MadeDrive { Kept = BackRecord("3.0.1") }, LockedStart("5e1f0a3c-7d42-4b8e-9a61-2c3d4e5f6a7c")).Before == "3.0.1" && BackOf(new MadeDrive { Kept = BackRecord("3.0.1") }, new byte[1 << 20]).Before == "3.0.1");
            Check("back: a boot partition that cannot be read is said", Throws(delegate { GoBack.Of(new KeyDisk(new byte[1 << 20]), 1 << 20, new KeyDisk(before), before.Length); }));
        }

        // The check of a drive (DriveCheck) and moving it (MovePlan), with what a trial leaves
        static void BackChecks()
        {
            var made = new MadeDrive();
            string kernel = MadeDrive.Md5(made.Kernel), system = MadeDrive.Md5(made.Files), other = new string('0', 32);
            foreach (MadeDrive d in new[] { new MadeDrive { Kept = BackRecord("3.0.1") }, new MadeDrive { Trial = BackRecord("3.0.1") } })
            {
                DriveCheck c = d.Check();
                Check("back: a drive that keeps the version before, or has one on trial, is whole: " + c.Files.Text, !c.Broken && c.Files.Text.Contains("own checksums"));
            }
            DriveCheck went = new MadeDrive { Back = BackRecord("3.0.1", kernel, system), KernelSum = other, SystemSum = other }.Check();
            Check("back: one that went back and has not started since is whole by the record, not by the sums of the other version: " + went.Files.Text,
                  !went.Broken && went.Files.Text == "Hades went back to 3.0.1, and finishes it when it starts.");
            went = new MadeDrive { Back = BackRecord("3.0.1", kernel, other), KernelSum = other, SystemSum = system }.Check();
            Check("back: ... and what is not as the record says has to be repaired: " + went.Files.Text, went.Broken && went.Files.Text.Contains("Not as it was written: SYSTEM"));
            string off = "Start Hades with this drive, turn it off from its menu and come back: that way everything is saved.";
            Func<string, string, string> named = delegate(string name, string shortName) { return MoveRefused(delegate(SparseDisk d) { MoveRootName(d, name, shortName); }); };
            Check("back: a drive that went back is started once before it is moved", named(".hades-trial-end", "HADES-~7   ") == off);
            Check("back: ... and one that keeps the version before, or has one on trial, is moved with it", named(".hades-kept", "HADES-~7   ") == null && named(".hades-trial", "HADES-~7   ") == null);
        }

        static string BackSays(MainForm form) { return KeySays(form); }

        static void BackInTheWindow()
        {
            MainForm.TestData before = MainForm.Test;
            string language = L.Language;
            L.Language = "en";
            var data = new MainForm.TestData { Back = new GoBack { Before = "3.0.1", Now = "3.1" } };
            DiskInfo has = MovesFrom();
            data.Disks.AddRange(new[] { Make(3, "USB Flash Drive 32GB", 7, 29, 'X'), has });
            MainForm.Test = data;
            var asked = new List<string>();
            bool fails = false;
            data.BackWork = delegate(bool put, bool take)
            {
                asked.Add(put ? "put" : "off");
                if (fails) throw new System.ComponentModel.Win32Exception(1167);
            };
            Action<int> until = delegate(int n) { Pump(delegate { return asked.Count >= n; }, 30); Pump(delegate { return true; }, 1); };
            try
            {
                using (var form = new MainForm(null))
                {
                    form.Show();
                    Pump(delegate { return !form.Scanning; }, 60);
                    form.Go(Page.Tools);
                    form.ChooseInTools(has);
                    form.PressInTool("Go back to the previous version");
                    string said = BackSays(form);
                    Check("back: its page names the version that is kept, and nothing is done until it is asked for", form.ToolShown is BackPage && asked.Count == 0 && said.Contains("3.0.1 is still here") &&
                          said.Contains("This drive has 3.1 now") && said.Contains("Go back to 3.0.1"));
                    form.PressInTool("Go back to 3.0.1");
                    until(1);
                    said = BackSays(form);
                    Check("back: once it is asked for, what comes next, and the way to change one's mind", asked.Count == 1 && asked[0] == "put" && said.Contains("It goes back to 3.0.1") &&
                          said.Contains("Start Hades with this drive") && said.Contains("Do not go back"));
                    form.PressInTool("Do not go back");
                    until(2);
                    said = BackSays(form);
                    Check("back: ... which takes the note off, and it can be asked for again", asked.Count == 2 && asked[1] == "off" && said.Contains("Request cancelled") && said.Contains("Go back to 3.0.1"));
                    fails = true;
                    form.PressInTool("Go back to 3.0.1");
                    until(3);
                    said = BackSays(form);
                    Check("back: a drive that goes away meanwhile: it is said in plain words, with the number of Windows", said.Contains("The drive stopped answering before the end") && said.Contains("1167") && said.Contains("Try again"));
                    fails = false;
                    form.PressInTool("Try again");
                    until(4);
                    Check("back: ... and trying again is the same request", asked.Count == 4 && asked[3] == "put");

                    data.Back = new GoBack { Now = "3.1" };
                    form.Go(Page.Tools);
                    form.Go(Page.Back);
                    Pump(delegate { return true; }, 1);
                    said = BackSays(form);
                    Check("back: with none kept there is a way too: another version, in the page of the update", said.Contains("only has the current version") && !said.Contains("Go back to 3") &&
                          form.PressInTool("Install another version") && form.InstallIsHere && asked.Count == 4);
                }
            }
            finally { MainForm.Test = before; L.Language = language; }
        }

        // 0 it is reading, 1 one is kept, 2 it was asked for, 3 none is kept, 4 asked for here, 5 to 7 why it could not
        static void BackTurn(MainForm form, MainForm.TestData data, int turn, DiskInfo usb)
        {
            data.Back = turn == 0 ? null : new GoBack { Before = turn == 3 ? null : "3.0.1", Now = turn == 5 ? null : "3.1", Waiting = turn == 2 };
            data.BackWork = delegate
            {
                if (turn == 5) throw KeyCannotException.Full();
                if (turn == 6) throw KeyCannotException.Broken("made up");
                if (turn == 7) throw new System.ComponentModel.Win32Exception(19);
            };
            form.Go(Page.Tools);
            form.ChooseInTools(usb);
            form.Go(Page.Back);
            Pump(delegate { return true; }, 1);
            if (turn < 4) return;
            MainForm.Press(form.ToolShown, L.F("Go back to {0}", "3.0.1"));
            Pump(delegate { return !((ToolPage)form.ToolShown).Working; }, 30);
        }

        static void BackPages()
        {
            string before = L.Language;
            MainForm.TestData was = MainForm.Test;
            var data = new MainForm.TestData();
            DiskInfo usb = MovesFrom();
            data.Disks.Add(usb);
            MainForm.Test = data;
            var unnamed = new List<string>();
            var said = new HashSet<string>();
            int named = 0;
            try
            {
                foreach (string code in L.Codes)
                {
                    L.Language = code;
                    using (var form = new MainForm(null))
                    {
                        form.Show();
                        Pump(delegate { return !form.Scanning; }, 60);
                        for (int turn = 0; turn <= 7; ++turn)
                        {
                            BackTurn(form, data, turn, usb);
                            Control page = form.ToolShown;
                            for (Control c = page.GetNextControl(page, true); c != null; c = page.GetNextControl(c, true))
                            {
                                if (!c.Visible || !(c is ButtonBase)) continue;
                                if (string.IsNullOrEmpty((c.AccessibilityObject.Name ?? "").Trim())) unnamed.Add(code + ": " + c.GetType().Name + " at " + c.Bounds); else ++named;
                            }
                            if (code == "en") Texts(page, said);
                        }
                    }
                }
            }
            finally { L.Language = before; MainForm.Test = was; }
            Check("back: everything that is pressed has a name for a screen reader (" + named + ")" + (unnamed.Count > 0 ? "; NOT: " + string.Join("; ", unnamed.ToArray()) : ""), unnamed.Count == 0 && named > 12 * L.Codes.Length);
            string[] away = said.Where(SendsAway).ToArray();
            Check("... and no word of it sends anybody away (" + said.Count + " texts)" + (away.Length > 0 ? ": " + string.Join(" / ", away) : ""), away.Length == 0 && said.Count > 20);
        }

        static void CaptureBack(string directory)
        {
            MainForm.TestData before = MainForm.Test;
            var data = new MainForm.TestData();
            DiskInfo usb = MovesFrom();
            data.Disks.AddRange(new[] { Make(3, "USB Flash Drive 32GB", 7, 29, 'X'), usb });
            MainForm.Test = data;
            try
            {
                using (var form = new MainForm(null))
                {
                    form.Show();
                    Pump(delegate { return !form.Scanning; }, 180);
                    foreach (KeyValuePair<int, string> t in new Dictionary<int, string> { { 1, "91-back" }, { 4, "92-back-asked" }, { 3, "93-back-none" }, { 7, "94-back-not-done" } })
                    {
                        BackTurn(form, data, t.Key, usb);
                        Save(form, Path.Combine(directory, t.Value + ".png"));
                    }
                }
                using (var guide = new GuideSheet("4821"))
                {
                    guide.Show();
                    Save(guide, Path.Combine(directory, "95-guide.png"));
                }
            }
            finally { MainForm.Test = before; }
        }
    }
}
