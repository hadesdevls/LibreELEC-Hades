// LibreELEC Hades installer for Windows: the tests of what is said when something does not go on, of how long is left, and of what a screen reader is
// told while a drive is worked on (part of --selftest). What it writes is for whoever works on the program: in English.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.IO;

namespace Hades.Installer
{
    static partial class SelfTest
    {
        static void Troubles(string directory)
        {
            foreach (var t in new[] { new { Code = 1167, Kind = Trouble.Kind.Gone, Said = "stopped answering" }, new { Code = 21, Kind = Trouble.Kind.Gone, Said = "stopped answering" },
                                      new { Code = 433, Kind = Trouble.Kind.Gone, Said = "stopped answering" }, new { Code = 19, Kind = Trouble.Kind.Protected, Said = "small switch" },
                                      new { Code = 1117, Kind = Trouble.Kind.Faulty, Said = "another port" }, new { Code = 23, Kind = Trouble.Kind.Faulty, Said = "another port" },
                                      new { Code = 5, Kind = Trouble.Kind.Denied, Said = "antivirus" } })
            {
                Exception inside = new IOException("The words of Windows", unchecked((int)0x80070000) | t.Code), plain = new Win32Exception(t.Code);
                string said = Trouble.Said(inside);
                Check("trouble: what Windows calls " + t.Code + " is said in words that say what to do, with its number: " + said.Replace("\r\n", " / "),
                      Trouble.Of(inside) == t.Kind && Trouble.Of(plain) == t.Kind && said.Contains(t.Said) && said.Contains(t.Code.ToString()) && !said.Contains("The words of Windows") && !SendsAway(said));
            }
            var own = new InvalidOperationException("what this program says itself");
            Check("trouble: what this program says itself is said as it is, and so is what is not known", Trouble.Said(own) == own.Message && Trouble.Said(new IOException("something else")) == "something else" &&
                  Trouble.Of(new IOException("full", unchecked((int)0x80070070))) == Trouble.Kind.Full);
            Check("trouble: a file that does not fit is told before it comes: " + Trouble.TooLittle(directory, long.MaxValue / 4), Trouble.TooLittle(directory, long.MaxValue / 4).Contains("Change...") &&
                  Trouble.TooLittle(directory, 1) == "" && Trouble.TooLittle(@"\\nobody\nothing", 1L << 50) == "");
            ImageGoes(directory);
            TimeLeft();
            WhileItWorks();
            WhichVersion(directory);
        }

        // The version that a drive has, before it is updated: which one is there, and what putting an earlier one over it does
        static void WhichVersion(string directory)
        {
            Check("versions: which one is older than which", Disks.Older("3.0.1", "3.1") && Disks.Older("3.0", "3.0.1") && Disks.Older("1.0-rc2", "1.0") && Disks.Older("1.0-rc1", "1.0-rc2") &&
                  Disks.Older("2.0.1", "10.0") && !Disks.Older("3.1", "3.1") && !Disks.Older("3.1.0", "3.1") && !Disks.Older("3.1", "3.0.1") && !Disks.Older("devel-20261230", "3.1") && !Disks.Older(null, "3.1") &&
                  !Disks.Older("3.1", null));
            long[] unused;
            byte[] img = MakeImage(4, true, out unused, 4, true, 1);
            string dir = Path.Combine(directory, "versions"), path = Path.Combine(dir, "LibreELEC-Hades-3.0.1-Generic.x86_64.img");
            Directory.CreateDirectory(dir);
            File.WriteAllBytes(path, img);
            File.WriteAllText(path + ".sha256", Sha(img, 0, img.Length) + "  " + Path.GetFileName(path) + "\n");
            MainForm.TestData before = MainForm.Test;
            string language = L.Language;
            L.Language = "en";
            MainForm.Test = new MainForm.TestData();
            try
            {
                var said = new List<string>();
                foreach (string has in new[] { "3.0", "3.1", null })
                {
                    DiskInfo d = MovesFrom();
                    d.Version = has;
                    MainForm.Test.Disks.Clear();
                    MainForm.Test.Disks.Add(d);
                    using (var form = new MainForm(path))
                    {
                        form.Show();
                        Pump(delegate { return !form.Scanning; }, 60);
                        form.SelectFirst();
                        Pump(delegate { return !form.Scanning && form.PanelSaid.StartsWith("Update"); }, 10);
                        said.Add(form.PanelSaid);
                    }
                }
                Check("versions: the panel says which one the drive has, and what going to an earlier one does: " + said[1], said[0].Contains("This drive has 3.0 now") && !said[0].Contains("earlier") &&
                      said[1].Contains("This drive has 3.1 now") && said[1].Contains("The image is of 3.0.1, an earlier version: settings that only 3.1 knows may be lost") && said[2].StartsWith("Update this Hades | Your settings"));
            }
            finally { MainForm.Test = before; L.Language = language; }
            // (a window that is closed lets go of its image a moment later)
            Pump(delegate { try { Directory.Delete(dir, true); } catch (IOException) { } return !Directory.Exists(dir); }, 20);
        }

        // The disk that the image is on goes away while it is written: it is not the fault of the drive that is written, and it is told apart
        static void ImageGoes(string directory)
        {
            var image = new SectorGone(new byte[16 << 20], 9 << 20);
            Exception why = null;
            try { while (Engine.FillFromImage(image, new byte[4 << 20]) > 0) { } }
            catch (Exception e) { why = e; }
            Check("trouble: an image that cannot be read to its end: " + (why == null ? "" : Trouble.Said(why)), why is ImageGoneException && Trouble.Said(why).Contains("The image could not be read to its end") &&
                  why.InnerException != null);
        }

        sealed class SectorGone : MemoryStream
        {
            readonly long from;
            public SectorGone(byte[] data, long from) : base(data) { this.from = from; }
            public override int Read(byte[] buffer, int offset, int count)
            {
                if (Position >= from) throw new IOException("the device is not connected", unchecked((int)0x8007048F));
                return base.Read(buffer, offset, (int)Math.Min(count, from - Position));
            }
        }

        static void TimeLeft()
        {
            const long mib = 1 << 20;
            double now = 0;
            var pace = new Countdown(delegate { return now; });
            long done = 0;
            var said = new List<double>();
            Action<int, double> goes = delegate(int seconds, double rate) { for (int i = 0; i < seconds * 4; ++i) { now += 0.25; done += (long)(rate * mib / 4); said.Add(pace.At(done)); } };
            pace.At(0);
            goes(3, 100);
            bool waits = said.TrueForAll(r => r == 0);
            goes(20, 100);
            bool knows = Math.Abs(said[said.Count - 1] / mib - 100) < 2;
            // (a memory stick whose fast cells are full: half a minute later what is said is the pace of now, not the mean of all)
            goes(40, 10);
            bool follows = Math.Abs(said[said.Count - 1] / mib - 10) < 1;
            // (it stops: what is left is not said to get shorter)
            double before = said[said.Count - 1];
            goes(20, 0);
            bool stalls = said[said.Count - 1] < before / 2;
            done = 0;
            said.Clear();
            goes(2, 50);
            Check("time left: nothing for the first seconds (" + waits + "), then the pace (" + knows + "), that of now when it changes (" + follows + ") and when it stops (" + stalls +
                  "), and again from nothing when something else starts (" + (said[said.Count - 1] == 0) + ")", waits && knows && follows && stalls && said[said.Count - 1] == 0);
            string[] left = { Countdown.Left(3000 * mib, 0), Countdown.Left(0, mib), Countdown.Left(30 * mib, mib), Countdown.Left(55 * mib, mib), Countdown.Left(601 * mib, mib), Countdown.Left(6000 * mib, mib),
                              Countdown.Left(30 * mib, mib, true), Countdown.Left(120 * mib, mib, true) };
            Check("time left: in words, and never less than it is: " + string.Join(" | ", left), string.Join("|", left) ==
                  "||Less than a minute left|About 1 min left|About 11 min left|About 1 h 40 min left|Less than a minute left, and then it is checked|About 2 min left, and then it is checked");
            Check("time left: the line with what is done, the speed and what is left: " + Countdown.Line("Writing", 600 * mib, 25e6), Countdown.Line("Writing", 600 * mib, 25e6) == "Writing    25 MB/s    About 26 sec left".Replace("About 26 sec left", "Less than a minute left") &&
                  Countdown.Line("Writing", 600 * mib, 0) == "Writing");
        }

        // The page of the work: it has the keyboard, and a screen reader is told each stage and each tenth, not each number
        static void WhileItWorks()
        {
            MainForm.TestData before = MainForm.Test;
            string language = L.Language;
            L.Language = "en";
            MainForm.Test = new MainForm.TestData();
            try
            {
                using (var form = new MainForm(null))
                {
                    form.Show();
                    Pump(delegate { return !form.Scanning; }, 60);
                    form.ShowWorking(0);
                    Pump(delegate { return true; }, 1);
                    WorkList work = form.WorkShown;
                    bool has = form.ActiveControl == work && work.TabStop && work.CanFocus;
                    int first = work.Told;
                    for (int i = 0; i <= 1000; ++i) work.Permille = i;
                    int told = work.Told - first;
                    Check("while it works, the keyboard is on the progress (" + has + "), which says the stage and how much (" + work.AccessibleName + "), and a screen reader is told " + told + " times, not 100",
                          has && work.AccessibleName.Contains("100%") && told >= 10 && told <= 13 && work.AccessibilityObject.Role == System.Windows.Forms.AccessibleRole.ProgressBar && work.AccessibilityObject.Value == "100%");
                    form.EndWorking();
                }
            }
            finally { MainForm.Test = before; L.Language = language; }
        }
    }
}
