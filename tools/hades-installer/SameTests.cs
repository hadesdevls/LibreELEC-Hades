// LibreELEC Hades installer for Windows: what an install and an update write when nothing but the drive is chosen, held as it
// was before the window got its tools (2.0): the same changes to the image, byte for byte, and the same work asked for by the
// window. Part of --selftest; "--same-plan <folder> <image>" writes the same list for a published image, to compare two builds of
// this program. What it writes is for whoever works on the program: in English.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Security.Cryptography;
using System.Text;
using System.Windows.Forms;

namespace Hades.Installer
{
    static partial class SelfTest
    {
        // What the sources of 2.0 gave (commit 90d50dadaeaa of this project). A change here is a change in what is written on the drive of
        // somebody who only installs or updates: it is never made to let this test pass.
        static readonly string[] SamePlans =
        {
            "whole, usb: 23 ec0c4ccfbf366952a0c6bcf0af0278c4 4b39c98d32b904568a5a7e40d0e96862 b8a572cd3d54a39f4113efbe9ea34e17",
            "whole, internal: 27 5afa0c1d1b3e76decc544605575bee58 502143a240a21df78fb7de22fb95a329 823e963180bb6856cc8e6d2158def825",
            "beside: 23 018ed995f6b6490058e3364d4564c84a e4042c55d97705ecdd0e1c006e222fce b4e36cd871e7ba0eb5bccb6d6308bc5d",
            "update, usb, old menus: none: 17 53322302fc5d880249545cada4d5fa2e 78da904517e09391a588507dd8ddd9f3",
            "update, usb, old menus: as the image: 17 53322302fc5d880249545cada4d5fa2e 78da904517e09391a588507dd8ddd9f3",
            "update, usb, old menus: 3 s, Intel option: 26 d0b1b76d31942414999077a44f5e5dad 084b397715f5f373acd74a9176e25841",
            "update, usb, old menus: before 1.0: 17 53322302fc5d880249545cada4d5fa2e 78da904517e09391a588507dd8ddd9f3",
            "update, internal, old menus: none: 21 cad39a7b3bf2b9d25df6b69e056ab263 7a6e8060a1bf34c92880b745981188cd",
            "update, internal, old menus: as the image: 21 cad39a7b3bf2b9d25df6b69e056ab263 7a6e8060a1bf34c92880b745981188cd",
            "update, internal, old menus: 3 s, Intel option: 30 3b47d137082455ce505a7b50e0d60508 75c9eb600759c8836f251f4eccca21cb",
            "update, internal, old menus: before 1.0: 21 cad39a7b3bf2b9d25df6b69e056ab263 7a6e8060a1bf34c92880b745981188cd",
            "whole, usb, with diagnostics: 40 eebfaa451c45f3dc2d38b89a621e0a3c 354c5b19c9dafba202cfb3cd011bd9b5 fe43d35a0f866073c5fa8f4942820057",
            "whole, internal, with diagnostics: 44 c088268bc2106c8f5d137daaa78c208f 4e3f145f80528ced4c9b9bf4f6ab0a14 ac2451a316858047d68da17801ccba76",
            "beside, with diagnostics: 40 bebdde34edb7066962dcfa04205fa4e5 b9cc4dec7da448ef12d2cf1eb13f7cb0 b4e36cd871e7ba0eb5bccb6d6308bc5d",
            "update, usb, old menus: none, with diagnostics: 34 52ad0a1d43ff90ed821798e500edd54a 9891a3824dae0e0781cbdfc64a1cfe6a",
            "update, usb, old menus: as the image, with diagnostics: 34 52ad0a1d43ff90ed821798e500edd54a 9891a3824dae0e0781cbdfc64a1cfe6a",
            "update, usb, old menus: 3 s, Intel option, with diagnostics: 43 a7633c735b2723fc6280298295dd0771 c3b18577db3881950f3f8f736089dc04",
            "update, usb, old menus: before 1.0, with diagnostics: 34 52ad0a1d43ff90ed821798e500edd54a 9891a3824dae0e0781cbdfc64a1cfe6a",
            "update, internal, old menus: none, with diagnostics: 38 d565d7dfa8c35b1fe8683078854566ac 9a3a2de49a402f0b7e315296d80786b8",
            "update, internal, old menus: as the image, with diagnostics: 38 d565d7dfa8c35b1fe8683078854566ac 9a3a2de49a402f0b7e315296d80786b8",
            "update, internal, old menus: 3 s, Intel option, with diagnostics: 47 b19c8f0b499a3417fa018365b1fd4229 965034a3e27e872a54c62bdbc5eb8a9b",
            "update, internal, old menus: before 1.0, with diagnostics: 38 d565d7dfa8c35b1fe8683078854566ac 9a3a2de49a402f0b7e315296d80786b8",
        };

        static readonly string[] SameOrders =
        {
            "a USB drive: whole Usb disk 3 <- same.img, diagnostics False, secure False; typed: UNSIGNED, ERASE",
            "a USB drive with Hades, updated: update Usb disk 5 <- same.img, diagnostics False, take False, secure False, twin False; typed: UNSIGNED, UPDATE",
            "a USB drive with Hades, installed again: whole Usb disk 5 <- same.img, diagnostics False, secure False; typed: UNSIGNED, ERASE",
            "an internal disk: beside disk 1 volume Z storage 68719476736 <- same.img, diagnostics False, secure False; typed: UNSIGNED, INSTALL",
            "an internal disk, whole: whole Internal disk 1 <- same.img, diagnostics False, secure False; typed: UNSIGNED, ERASE",
            "an internal disk with Hades, updated: update Internal disk 6 <- same.img, diagnostics False, take False, secure False, twin False; typed: UNSIGNED, UPDATE",
        };

        const string SameStorage = "0f1e2d3c-4b5a-6978-8796-a5b4c3d2e1f0";

        // An image with all that an install or an update may change, as a current one has it: what hides the internal disks, the
        // partition table, the serial number of the boot partition in its boot sector, its 8 entries and its 4 lines of GRUB, the
        // storage by its UUID (and that in its superblock and its copy), the wait and the options of the start, the switch of the
        // diagnostics and their kernel line.
        static byte[] SameImage()
        {
            byte[] img = IdImage();
            Put(img, P1 * S + 45000, "\n" + BootMenus.Feature + "SAY Wait for run mode to start automatically in " + BootMenus.Words(5) +
                                     "\nDEFAULT run\nTIMEOUT 050\nPROMPT 1\n");
            Put(img, 25L * 1048576 - 8, "\nset timeout=\"05\"\n");
            long[] places = { P1 * S + 50000, P1 * S + 51000, P1 * S + 52000, 22L * 1048576 - 15, 31L * 1048576, 41L * 1048576,
                              45L * 1048576, 60L * 1048576 };
            for (int i = 0; i < places.Length; ++i)
                Put(img, places[i], (i < 6 ? " quiet i915.hdmi_hdr_gmp=0 amdgpu.dvbridge_dce=0" : " vga=current") + " initcall_debug=0 log_buf_len=0M\n");
            return img;
        }

        static Ids SameIds(ImagePlan plan, bool table)
        {
            var ids = new Ids();
            if (table)
            {
                ids.Disk = new Guid("11111111-2222-4333-8444-555555555555");
                ids.System = new Guid("22222222-3333-4444-8555-666666666666");
                ids.Storage = new Guid("33333333-4444-4555-8666-777777777777");
            }
            ids.HasSerial = Identity.KnowsSerial(plan);
            ids.Serial = 0xA1B2C3D4;
            if (Identity.KnowsStorage(plan)) ids.StorageFs = "44444444-5555-4666-8777-888888888888";
            return ids;
        }

        static string Digest(List<Patch> patches)
        {
            using (var all = new MemoryStream())
            {
                foreach (Patch p in patches)
                {
                    all.Write(BitConverter.GetBytes(p.Offset), 0, 8);
                    all.Write(BitConverter.GetBytes(p.Bytes.Length), 0, 4);
                    all.Write(p.Bytes, 0, p.Bytes.Length);
                }
                using (var sha = SHA256.Create()) return patches.Count + " " + Words.Hex(sha.ComputeHash(all.ToArray())).Substring(0, 32);
            }
        }

        // The changes to an image for each way of writing it, in order, each with how many they are and their digest; and, written: what
        // ends up on the drive (the hash that the installer itself gives of what it wrote and read back).
        static List<string> PlansOf(ImagePlan plan, bool written)
        {
            var lines = new List<string>();
            foreach (bool diagnostics in new[] { false, true })
            {
                string box = diagnostics ? ", with diagnostics" : "";
                foreach (bool inside in new[] { false, true })
                {
                    List<Patch> whole = Engine.Patches(plan, inside, true, null, diagnostics, null, null, SameIds(plan, true));
                    string line = "whole, " + (inside ? "internal" : "usb") + box + ": " + Digest(whole);
                    if (written)
                    {
                        long size = (plan.Size + (12L << 20)) >> 20 << 20;
                        var disk = new ProbeStream(Disk(size));
                        WriteResult r = Engine.WriteWhole(plan, disk, size, whole, null, null);
                        disk.Position = 0;
                        var got = new byte[size];
                        disk.Read(got, 0, got.Length);
                        line += " " + (r.Verified ? r.Written.Substring(0, 32) : "NOT VERIFIED") + " " + Sha(got, 0, got.Length).Substring(0, 32);
                    }
                    lines.Add(line);
                }
                List<Patch> beside = Engine.Patches(plan, true, false, null, diagnostics, null, null, SameIds(plan, false));
                lines.Add("beside" + box + ": " + Digest(beside) + (written ? WrittenPart(plan, beside, plan.System) + WrittenPart(plan, beside, plan.Storage) : ""));
                foreach (bool inside in new[] { false, true })
                    foreach (string menus in new[] { "none", "as the image", "3 s, Intel option", "before 1.0" })
                    {
                        BootChoices old = menus == "none" ? null
                                        : menus == "before 1.0" ? BootMenus.FromText(Unmarked(Syslinux("TIMEOUT 100\n", BootMenus.Words(10))), Unmarked(Grub("set timeout=\"10\"\n")))
                                        : menus == "as the image" ? BootMenus.FromText(Syslinux("TIMEOUT 050\n", BootMenus.Words(5)), Grub("set timeout=\"05\"\n"))
                                        : BootMenus.FromText(Syslinux("TIMEOUT 030\n", BootMenus.Words(3), "1"), Grub("set timeout=\"03\"\n", "1"));
                        List<Patch> update = Engine.Patches(plan, inside, false, SameStorage, diagnostics, old, null, Identity.Keep(0xCAFEF00D));
                        lines.Add("update, " + (inside ? "internal" : "usb") + ", old menus: " + menus + box + ": " + Digest(update) +
                                  (written ? WrittenPart(plan, update, plan.System) : ""));
                    }
            }
            return lines;
        }

        static string WrittenPart(ImagePlan plan, List<Patch> patches, ImagePart where)
        {
            var part = new Engine.Target();
            var to = new MemoryStream();
            to.SetLength(where.Size);
            part.Stream = to; part.Capacity = where.Size; part.From = where.Start; part.Length = where.Size;
            Engine.Write(plan, new[] { part }, patches, null, null);
            return " " + (part.Result.Verified ? part.Result.Written.Substring(0, 32) : "NOT VERIFIED");
        }

        // What the window asks Operations for when a person chooses a drive and presses its button, with every option as the window has it:
        // the work is only written down (Operations.Asked), and the questions before it are answered as a person who says yes.
        static List<string> OrdersOf(string image)
        {
            var orders = new List<string>();
            var data = new MainForm.TestData();
            data.Spare = 700L << 30;
            DiskInfo stick = Make(3, "USB Flash Drive 32GB", 7, 29, 'X'), second = Make(1, "WD Blue SN580 1TB", 17, 931, 'Z');
            PartitionInfo system, storage;
            DiskInfo usb = HadesDisk(5, '\0', out system, out storage), inner = HadesDisk(6, '\0', out system, out storage, Part(1, 900L << 30, Disks.BasicType, 'D'));
            usb.BusType = 7;
            usb.HasHades = inner.HasHades = true;
            data.Keep.Windows = 'C';
            data.Keep.Letters.Add('C');
            foreach (DiskInfo d in new[] { stick, second, usb, inner }) data.Disks.Add(d);
            MainForm.TestData before = MainForm.Test;
            MainForm.Test = data;
            string asked = "";
            Operations.Asked = delegate(string what) { orders.Add(what); };
            var answers = new Timer { Interval = 40 };
            answers.Tick += delegate
            {
                foreach (Form f in new List<Form>(Forms()))
                {
                    var question = f as ConfirmForm;
                    if (question != null && question.Visible) asked += (asked.Length > 0 ? ", " : "") + question.AnswerYes();
                }
            };
            answers.Start();
            try
            {
                Action<string, DiskInfo, bool, Action<MainForm>> run = delegate(string name, DiskInfo disk, bool internalPlace, Action<MainForm> press)
                {
                    using (var form = new MainForm(image))
                    {
                        form.Show();
                        Pump(delegate { return !form.Scanning; }, 60);
                        if (internalPlace) form.ShowInternal();
                        Pump(delegate { return !form.Scanning; }, 60);
                        bool there = form.SelectDisk(disk);
                        Pump(delegate { return !form.Scanning && (form.GoReady || form.UpdateReady); }, 60);
                        int had = orders.Count;
                        asked = "";
                        press(form);
                        Pump(delegate { return orders.Count > had; }, 60);
                        string order = orders.Count > had ? orders[orders.Count - 1] : "NOTHING ASKED" + (there ? "" : ": the disk is not offered");
                        if (orders.Count > had) orders.RemoveAt(orders.Count - 1);
                        orders.Add(name + ": " + order + "; typed: " + asked);
                        Pump(delegate { return true; }, 1);
                    }
                    ImageFile.Release();
                };
                run("a USB drive", stick, false, f => f.PressGo());
                run("a USB drive with Hades, updated", usb, false, f => f.PressUpdate());
                run("a USB drive with Hades, installed again", usb, false, f => f.PressGo());
                run("an internal disk", second, true, f => f.PressGo());
                run("an internal disk, whole", second, true, delegate(MainForm f) { f.ChooseWhole(); Pump(delegate { return f.GoReady; }, 30); f.PressGo(); });
                run("an internal disk with Hades, updated", inner, true, f => f.PressUpdate());
            }
            finally
            {
                answers.Stop();
                answers.Dispose();
                Operations.Asked = null;
                MainForm.Test = before;
            }
            return orders;
        }

        static List<Form> Forms()
        {
            var all = new List<Form>();
            foreach (Form f in Application.OpenForms) all.Add(f);
            return all;
        }

        static void SameAsBefore(string directory)
        {
            string file = Path.Combine(directory, "same.img"), language = L.Language;
            L.Language = "en";
            try
            {
                byte[] img = SameImage();
                File.WriteAllBytes(file, img);
                File.WriteAllText(file + ".sha256", Sha(img, 0, img.Length) + "  same.img\n");
                ImagePlan plan = Engine.Plan(file, true, null, null);
                Check("the image of \"nothing changes\" has all that an install or an update may change",
                      Identity.KnowsSerial(plan) && Identity.KnowsStorage(plan) && plan.HasBootChoices && plan.SwitchOffset >= 0 && plan.HideOffsets.Count == 4 &&
                          plan.DiagLineOffsets.Count == 8 && plan.DiagBufferOffsets.Count == 8 && plan.OptionOffsets[0].Count == 6 && plan.HidesOtherDisks);
                SameList("what an install and an update write is what 2.0 wrote, byte for byte", PlansOf(plan, true), SamePlans);
                SameList("what the window asks for when only the drive is chosen is what the window of 2.0 asked for", OrdersOf(file), SameOrders);
            }
            finally
            {
                L.Language = language;
                File.Delete(file);
                File.Delete(file + ".sha256");
            }
        }

        static void SameList(string what, List<string> now, string[] before)
        {
            int bad = 0;
            for (int i = 0; i < Math.Max(now.Count, before.Length); ++i)
            {
                string a = i < before.Length ? before[i] : "(nothing)", b = i < now.Count ? now[i] : "(nothing)";
                if (a == b) continue;
                ++bad;
                Say("      was: " + a);
                Say("      now: " + b);
            }
            Check(what + " (" + now.Count + " cases, " + bad + " differ)", bad == 0 && now.Count > 0);
        }

        // The changes to a published image, into <folder>\same-plan.txt: two builds of this program are compared by it
        public static int SamePlan(string directory, string image)
        {
            Directory.CreateDirectory(directory);
            ImagePlan plan = Engine.Plan(image, true, null, null);
            List<string> lines = PlansOf(plan, false);
            lines.Insert(0, string.Format(CultureInfo.InvariantCulture, "{0} bytes, system at {1} ({2}), storage at {3} ({4}); serial {5}, storage {6}, choices {7}, switch {8}",
                                          plan.Size, plan.System.Start, plan.System.Size, plan.Storage.Start, plan.Storage.Size, Identity.KnowsSerial(plan),
                                          Identity.KnowsStorage(plan), plan.HasBootChoices, plan.SwitchOffset));
            File.WriteAllLines(Path.Combine(directory, "same-plan.txt"), lines.ToArray(), new UTF8Encoding(false));
            return 0;
        }
    }
}
