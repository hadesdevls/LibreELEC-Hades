// LibreELEC Hades installer for Windows: what the window has to keep whatever it looks like: its typeface has every letter that it is asked
// to draw, everything that is pressed has a name that a screen reader can say, in every language, and nothing of the disks is read in the
// thread of the window. Part of --selftest. What it writes is for whoever works on the program: in English.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Windows.Forms;

namespace Hades.Installer
{
    static partial class SelfTest
    {
        static byte[] Resource(string name)
        {
            using (Stream st = System.Reflection.Assembly.GetExecutingAssembly().GetManifestResourceStream("Hades.Installer." + name))
            using (var to = new MemoryStream())
            {
                st.CopyTo(to);
                return to.ToArray();
            }
        }

        // The letters of a TrueType font: its table "cmap", format 4 (Unicode, the plane that a char of C# can say)
        static HashSet<int> Letters(byte[] f)
        {
            Func<int, int> u16 = at => f[at] << 8 | f[at + 1];
            Func<int, int> u32 = at => u16(at) << 16 | u16(at + 2);
            var all = new HashSet<int>();
            for (int t = 0; t < u16(4); ++t)
            {
                int entry = 12 + 16 * t;
                if (System.Text.Encoding.ASCII.GetString(f, entry, 4) != "cmap") continue;
                int cmap = u32(entry + 8);
                for (int n = 0; n < u16(cmap + 2); ++n)
                {
                    int sub = cmap + u32(cmap + 4 + 8 * n + 4);
                    if (u16(sub) != 4) continue;
                    int segs = u16(sub + 6) / 2, ends = sub + 14, starts = ends + 2 * segs + 2, deltas = starts + 2 * segs, offsets = deltas + 2 * segs;
                    for (int i = 0; i < segs; ++i)
                        for (int c = u16(starts + 2 * i); c <= u16(ends + 2 * i) && c < 0xFFFF; ++c)
                        {
                            int off = u16(offsets + 2 * i), glyph;
                            if (off == 0) glyph = (c + u16(deltas + 2 * i)) & 0xFFFF;
                            else
                            {
                                glyph = u16(offsets + 2 * i + off + 2 * (c - u16(starts + 2 * i)));
                                if (glyph != 0) glyph = (glyph + u16(deltas + 2 * i)) & 0xFFFF;
                            }
                            if (glyph != 0) all.Add(c);
                        }
                }
            }
            return all;
        }

        static void Watch(Control of, EventHandler went)
        {
            foreach (Control c in of.Controls)
            {
                c.LocationChanged += went;
                c.SizeChanged += went;
                Watch(c, went);
            }
        }

        static void Look(string directory)
        {
            string language = L.Language;
            L.Language = "en";
            var missing = new List<string>();
            foreach (string name in new[] { "jost-regular.ttf", "jost-medium.ttf", "jost-semibold.ttf" })
            {
                HashSet<int> has = Letters(Resource(name));
                for (int c = 0x20; c < 0xFFFF; ++c) if (c != 0x7F && Ui.Covers((char)c) && !has.Contains(c)) missing.Add(name + " U+" + c.ToString("X4"));
            }
            Check("the typeface of the window has every letter that it is asked to draw" + (missing.Count > 0 ? ": not " + string.Join(", ", missing.ToArray()) : ""),
                  missing.Count == 0 && Ui.Covers("Añadir «ß» Čzł İğ Привет “”") && !Ui.Covers("日本") && !Ui.Covers("한") && !Ui.Covers("Ω"));
            HashSet<int> digits = Letters(Resource("jost-digits.ttf"));
            bool all = true;
            foreach (string code in L.Codes)
            {
                L.Language = code;
                foreach (char c in L.F("{0}%", "0123456789")) all &= digits.Contains(c) || Ui.F(62, "light").Name.StartsWith("Segoe", StringComparison.Ordinal);
            }
            L.Language = "en";
            Check("the large digits of the progress have what each language writes a percentage with", all);
            Check("Windows gives the window its own typeface, and another that has them for the letters that it has not",
                  Ui.F(16).Name == "Hades Jost" && Ui.F(16, "medium").Name == "Hades Jost Medium" && Ui.F(16, "semi").Name == "Hades Jost SemiBold" &&
                  Ui.F(62, "light").Name == "Hades Jost Light" && Ui.For("Datos", Ui.F(16)).Name == "Hades Jost" && Ui.For("データ", Ui.F(16)).Name == "Segoe UI");
            // (26 at 150 % and 39 at 100 % are the same font: which of the two was asked for first does not count)
            float scale = Ui.Scale;
            bool sizes = true;
            foreach (string code in new[] { "en", "zh_cn", "zh_tw", "ja", "ko" })
            {
                L.Language = code;
                Ui.Scale = 1.5f;
                sizes &= Math.Abs(Ui.For("データ", Ui.F(26, "medium")).Size - 39 * 0.93f) < 0.01f;
                Ui.Scale = 1f;
                sizes &= Math.Abs(Ui.For("データ", Ui.F(39, "medium")).Size - 39 * 0.93f) < 0.01f && Math.Abs(Ui.For("データ", Ui.F(26, "medium")).Size - 26 * 0.93f) < 0.01f;
            }
            Ui.Scale = scale;
            L.Language = "zh_cn";
            bool whole = Ui.F(16).Name == "Microsoft YaHei UI";
            L.Language = "ja";
            whole &= Ui.F(27, "semi").Name == "Yu Gothic UI Semibold";
            L.Language = "en";
            Check("a text keeps its size when the window goes to a display of another scale and back", sizes);
            Check("Chinese, Japanese and Korean have the typeface that Windows has for each", whole);
            Check("the window is drawn at the scale of its display where it fits there, and at the most that fits where not",
                  Ui.Fitted(1f, new Rectangle(0, 0, 1920, 1040)) == 1f && Ui.Fitted(1.5f, new Rectangle(0, 0, 3840, 2100)) == 1.5f &&
                  Ui.Fitted(1.5f, new Rectangle(0, 0, 1920, 1032)) < 1.42f && Ui.Fitted(1.5f, new Rectangle(0, 0, 1920, 1032)) > 1.4f &&
                  Ui.Fitted(2f, new Rectangle(0, 0, 800, 600)) == 0.8f);

            string file = Path.Combine(directory, "look.img");
            byte[] img = SameImage();
            File.WriteAllBytes(file, img);
            var data = new MainForm.TestData();
            data.Spare = 700L << 30;
            data.Disks.Add(Make(3, "USB Flash Drive 32GB", 7, 29, 'X'));
            data.Disks.Add(Make(1, "WD Blue SN580 1TB", 17, 931, 'Z'));
            MainForm.TestData before = MainForm.Test;
            MainForm.Test = data;
            try
            {
                // what can be pressed or chosen says what it is, on every page and in every language; and the window laid out again with nothing
                // new moves nothing (each move is drawn, and it is laid out at every change)
                var moved = new List<string>();
                var unnamed = new List<string>();
                var menus = new List<string>();
                int named = 0;
                foreach (string code in L.Codes)
                {
                    L.Language = code;
                    using (var form = new MainForm(file))
                    {
                        form.Show();
                        Pump(delegate { return !form.Scanning; }, 60);
                        Action<string> look = delegate(string where)
                        {
                            for (Control c = form.GetNextControl(form, true); c != null; c = form.GetNextControl(c, true))
                            {
                                if (!c.Visible || !(c is ButtonBase || c is ListControl || c is LinkLabel || c is NumericUpDown || c is TextBoxBase)) continue;
                                if (c.Parent is NumericUpDown) continue; // (a part of it)
                                string name = c.AccessibilityObject.Name;
                                if (string.IsNullOrEmpty(name) || name.Trim().Length == 0) unnamed.Add(code + ", " + where + ": " + c.GetType().Name + " at " + c.Bounds);
                                else ++named;
                            }
                        };
                        bool still = false;
                        EventHandler went = delegate(object s, EventArgs e) { if (still) moved.Add(code + ": " + s.GetType().Name + " to " + ((Control)s).Bounds); };
                        Watch(form, went);
                        look("install");
                        still = true;
                        form.ShowInstall();
                        still = false;
                        form.ShowInternal();
                        Pump(delegate { return !form.Scanning; }, 60);
                        form.SelectFirst();
                        look("internal disk");
                        still = true;
                        form.ShowInstall();
                        still = false;
                        form.ShowOptions();
                        look("options");
                        form.ShowDone(data.Disks[0], Place.Usb, false);
                        look("done");
                        form.HideDone();
                        menus.Add(form.MenuText(true, true) + "\n---\n" + form.MenuText(false, true) + "\n---\n" + form.MenuText(false, false));
                    }
                    ImageFile.Release();
                }
                L.Language = "en";
                Check("everything that is pressed or chosen has a name for a screen reader (" + named + " of them, in every language)" +
                      (unnamed.Count > 0 ? "; NOT: " + string.Join("; ", unnamed.ToArray()) : ""), unnamed.Count == 0 && named > 15 * L.Codes.Length);

                // (the names of 3.0 are those that the menu shows, in English in every language; the ones before it have theirs)
                string[] names3 = { "Start LibreELEC Hades  ", "Start and see the disks of the PC  ", "Try without saving anything  ", "Install on a disk  " };
                int right = 0;
                foreach (string menu in menus)
                {
                    string[] three = menu.Split(new[] { "\n---\n" }, StringSplitOptions.None);
                    bool ok = Array.TrueForAll(names3, delegate(string name) { return three[0].Contains("•  " + name); }) && !three[0].Contains("•  Live") &&
                              three[1].Split('•').Length == 5 && three[2].Split('•').Length == 4;
                    foreach (string older in new[] { three[1], three[2] })
                        ok &= older.Contains("•  Live  ") && older.Contains("•  Installer  ") && !Array.Exists(names3, delegate(string name) { return older.Contains(name); });
                    if (ok) ++right;
                }
                Check("\"Good to know\" names the entries of the boot menu as the image that was chosen does, in every language: " + right + " of " + menus.Count,
                      right == L.Codes.Length && menus.Count == right);

                Check("the window laid out again with nothing new moves nothing, in every language" + (moved.Count > 0 ? "; MOVED: " + string.Join("; ", moved.ToArray()) : ""),
                      moved.Count == 0);

                // the disks are read away from the thread of the window: it opens without waiting for them, with nothing to press until they come
                data.Slowly = true;
                using (var form = new MainForm(file))
                {
                    form.Show();
                    bool waits = form.Offered == 0 && !form.GoReady && form.EmptyText == L.T("Looking at the drives of this PC...");
                    Pump(delegate { return form.Offered > 0 && !form.Scanning; }, 60);
                    form.SelectFirst();
                    Pump(delegate { return form.GoReady; }, 30);
                    bool comes = form.Offered == 1 && form.GoReady;
                    form.DevicesChangedForTest();
                    bool again = form.Offered == 1 && !form.GoReady; // (what was there stays on show, and the button waits)
                    Pump(delegate { return form.GoReady; }, 30);
                    Check("the disks are read off the thread of the window: it opens at once and waits for them (" + waits + "), they come (" + comes +
                          "), and while they are read again the button waits (" + again + ")", waits && comes && again && form.GoReady);
                }
                ImageFile.Release();
                data.Slowly = false;
                // a PC that starts by BIOS: a USB drive, said as what there is to do
                data.Bios = true;
                using (var form = new MainForm(file))
                {
                    form.Show();
                    Pump(delegate { return !form.Scanning; }, 60);
                    Check("on a PC that starts by BIOS the window offers the USB drives and says so", form.InsideOff && form.HintText.Contains("USB"));
                }
                ImageFile.Release();
            }
            finally
            {
                MainForm.Test = before;
                L.Language = language;
                File.Delete(file);
            }
        }
    }
}
