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

        [System.Runtime.InteropServices.DllImport("user32.dll", EntryPoint = "SendMessageW")]
        static extern IntPtr Send(IntPtr hwnd, int msg, IntPtr wparam, IntPtr lparam);
        static void Press(Control c, System.Windows.Forms.Keys k) { Send(c.Handle, 0x0100, (IntPtr)(int)k, (IntPtr)1); Send(c.Handle, 0x0101, (IntPtr)(int)k, (IntPtr)1); }
        static void Type(TextBox box, string what)
        {
            box.SelectAll();
            Send(box.Handle, 0x0102, (IntPtr)8, (IntPtr)1); // (what was there goes, as with the key that deletes)
            foreach (char c in what) Send(box.Handle, 0x0102, (IntPtr)c, (IntPtr)1);
        }

        // The space for Hades and the partition that gives it, as the keyboard, the mouse and a screen reader have them. The messages are
        // those that Windows sends.
        static void Numbers(string image)
        {
            var orders = new List<string>();
            string asked = "";
            var answers = new Timer { Interval = 40 };
            answers.Tick += delegate
            {
                foreach (Form f in Forms())
                {
                    var question = f as ConfirmForm;
                    if (question != null && question.Visible) { asked = question.Said; question.AnswerYes(); }
                }
            };
            Operations.Asked = delegate(string what) { orders.Add(what); };
            try
            {
                using (var form = new MainForm(image))
                {
                    form.Show();
                    form.ShowInternal();
                    form.SelectFirst();
                    Pump(delegate { return form.GoReady; }, 60);
                    Amount size = form.SizeControl;
                    TextBox box = size.Box;
                    ComboBox from = form.VolumeControl.Box;
                    var buttons = new List<PillButton>();
                    foreach (Control c in box.Parent.Controls) if (c is PillButton) buttons.Add((PillButton)c);
                    PillButton less = buttons[0], more = buttons[1];
                    int told = 0;
                    Action changed = size.Changed;
                    size.Changed = delegate { ++told; changed(); };
                    AccessibleObject a = box.AccessibilityObject, v = from.AccessibilityObject;
                    Check("the space for Hades: what a screen reader says of it: " + a.Name + ", " + a.Role + ", " + a.Value,
                          size.Visible && size.Value == 64 && size.Least == 8 && size.Most == 699 && a.Name == "Space for Hades (GB)" && a.Role == AccessibleRole.SpinButton && a.Value == "64");
                    Check("... and of its two buttons, which the Tab key goes past: " + less.AccessibilityObject.Name + ", " + more.AccessibilityObject.Name,
                          less.AccessibilityObject.Name == "Less space for Hades" && more.AccessibilityObject.Name == "More space for Hades" &&
                          less.AccessibilityObject.Role == AccessibleRole.PushButton && !less.TabStop && !more.TabStop && box.TabStop);
                    Check("... and of the partition: " + v.Name + ", " + v.Role + ", " + v.Value, form.VolumeControl.Visible && v.Name == "Partition to shrink:" &&
                          v.Role == AccessibleRole.ComboBox && v.Value == from.SelectedItem.ToString() && v.Value.StartsWith("Z:"));

                    Press(box, System.Windows.Forms.Keys.Up);
                    bool up = size.Value == 65 && box.Text == "65" && told == 1 && form.StatusText.Contains("65 GB");
                    Press(box, System.Windows.Forms.Keys.Down);
                    Press(box, System.Windows.Forms.Keys.Down);
                    bool down = size.Value == 63;
                    Press(box, System.Windows.Forms.Keys.PageUp);
                    bool pages = size.Value == 73;
                    Press(box, System.Windows.Forms.Keys.PageDown);
                    pages &= size.Value == 63;
                    Send(box.Handle, 0x020A, (IntPtr)(120 << 16), IntPtr.Zero);
                    bool wheel = size.Value == 64;
                    Send(box.Handle, 0x020A, (IntPtr)(-120 << 16), IntPtr.Zero);
                    wheel &= size.Value == 63;
                    Check("... the arrows and the wheel change it one by one, Page Up and Page Down ten by ten, and the window says each: " + up + ", " + down + ", " + pages + ", " + wheel,
                          up && down && pages && wheel);

                    Type(box, "12x8");
                    bool typed = size.Value == 128 && box.Text == "128" && form.StatusText.Contains("128 GB");
                    Type(box, "5");
                    bool waits = size.Value == 128 && box.Text == "5" && box.ForeColor == Ui.WarmText;
                    Send(box.Handle, 0x0008, IntPtr.Zero, IntPtr.Zero); // WM_KILLFOCUS
                    bool least = size.Value == 8 && box.Text == "8" && box.ForeColor == Ui.Text && !less.Enabled && more.Enabled;
                    Type(box, "9999");
                    Press(box, System.Windows.Forms.Keys.Enter);
                    bool most = size.Value == 699 && box.Text == "699" && less.Enabled && !more.Enabled;
                    Press(box, System.Windows.Forms.Keys.Up);
                    most &= size.Value == 699;
                    Type(box, "");
                    Press(box, System.Windows.Forms.Keys.Enter);
                    bool none = size.Value == 699 && box.Text == "699";
                    Check("... what is typed counts when it may be; what may not is marked, and goes to the nearest once the box is left or with Enter; and no letter gets in: " +
                          typed + ", " + waits + ", " + least + ", " + most + ", " + none, typed && waits && least && most && none);

                    size.Range(8, 699, 64);
                    more.PerformClick();
                    less.PerformClick();
                    less.PerformClick();
                    bool one = size.Value == 63;
                    Send(more.Handle, 0x0201, (IntPtr)1, (IntPtr)0x00080008);
                    Pump(delegate { return size.Value >= 100; }, 10);
                    int held = size.Value;
                    Send(more.Handle, 0x0202, IntPtr.Zero, (IntPtr)0x00080008);
                    int after = size.Value;
                    Pump(delegate { return false; }, 1);
                    bool stops = held >= 100 && held % 10 == 0 && after == held && size.Value == held;
                    more.PerformClick();
                    stops &= size.Value == held + 1;
                    Send(less.Handle, 0x0201, (IntPtr)1, (IntPtr)0x00080008);
                    Pump(delegate { return size.Value == 8; }, 20);
                    bool foot = size.Value == 8 && !less.Enabled;
                    Send(less.Handle, 0x0202, IntPtr.Zero, (IntPtr)0x00080008);
                    size.Range(8, 699, 64);
                    less.PerformClick();
                    foot &= size.Value == 63;
                    Check("... its buttons count one each click; held down they go on, by tens at last, and stop when they are let go, or at the end: " + one + ", " + stops + " (" + held + "), " + foot,
                          one && stops && foot);

                    // (a number that was typed and is still in the box when the button is pressed: what is asked is what is done)
                    answers.Start();
                    Type(box, "3");
                    form.PressGo();
                    Pump(delegate { return orders.Count > 0; }, 20);
                    Check("... what is asked before making the room, and what is done, is the number that counts: " + string.Join("; ", orders.ToArray()) + "; " + asked.Replace("\r\n", " / "),
                          orders.Count == 1 && orders[0].StartsWith("beside disk 1 volume Z storage " + (8L << 30)) && asked.Contains("8.1 GB smaller") && size.Value == 8);
                    Pump(delegate { return true; }, 1);
                }
                ImageFile.Release();
            }
            finally
            {
                answers.Dispose();
                Operations.Asked = null;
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
            foreach (string code in new[] { "en", "zh_cn", "zh_tw", "ja", "ko", "ar", "he", "fa" })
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
            var cut = new List<string>();
            foreach (string code in L.Codes)
                foreach (float x in new[] { 1f, 1.25f, 1.5f, 2f })
                {
                    L.Language = code;
                    Ui.Scale = x;
                    using (var on = new Panel())
                    using (var amount = new Amount("GB"))
                    {
                        on.Controls.Add(amount);
                        amount.Range(8, 99999, 64);
                        amount.Arrange(0, 0, 200);
                        Control frame = amount.Box.Parent, unit = null;
                        foreach (Control c in frame.Controls) if (c is Say) unit = c;
                        Size needs = TextRenderer.MeasureText(unit.Text, unit.Font, Size.Empty, TextFormatFlags.NoPadding);
                        if (unit.Height < needs.Height || unit.Width < needs.Width || unit.Bottom > frame.Height || unit.Top != amount.Box.Top || unit.Left < amount.Box.Right)
                            cut.Add(code + " " + x + ": " + unit.Bounds + ", " + needs);
                    }
                }
            Ui.Scale = scale;
            L.Language = "en";
            Check("the unit of a number is whole beside it, in every language and at each scale" + (cut.Count > 0 ? ": not " + string.Join("; ", cut.ToArray()) : ""), cut.Count == 0);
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
                                if (!c.Visible || !(c is ButtonBase || c is ListControl || c is LinkLabel || c is TextBoxBase)) continue;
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

                Numbers(file);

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
