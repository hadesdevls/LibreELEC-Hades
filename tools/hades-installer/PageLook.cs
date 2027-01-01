// LibreELEC Hades installer for Windows: the page that says what Hades will have on this PC. What is read and what is said of it are in
// PcLook.cs; nothing of it is kept or sent.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;

namespace Hades.Installer
{
    // The PC, the cable and the display, drawn
    sealed class Strip : Box
    {
        public string From = "", FromMore = "", Link = "", To = "", ToMore = "";
        const TextFormatFlags Flags = TextFormatFlags.Left | TextFormatFlags.WordBreak | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix;

        public Strip() { AccessibleRole = AccessibleRole.StaticText; }

        public void Tell(string from, string fromMore, string link, string to, string toMore)
        {
            From = from; FromMore = fromMore; Link = link; To = to; ToMore = toMore;
            AccessibleName = L.List(new[] { from, link.Length > 0 ? link : null, to + (toMore.Length > 0 ? " (" + toMore + ")" : "") });
            Invalidate();
        }

        int Side { get { return (Width - Ui.S(2 * 24 + 160)) / 2; } } // (the words of an end, with its drawing: pixels)
        int Words { get { return Side - Ui.S(72 + 14); } }

        int High(IDeviceContext g, string name, string more)
        {
            return Ui.LinesHeight(g, name, Ui.F(19f, "medium"), Words, Flags) + (more.Length > 0 ? Ui.LinesHeight(g, more, Ui.F(15f), Words, Flags) : 0);
        }

        public int Needed(int least) { return Math.Max(least, (int)Math.Ceiling(Math.Max(High(null, From, FromMore), High(null, To, ToMore)) / Ui.Scale) + 32); }

        void End(Graphics g, int x, string sign, string name, string more)
        {
            var disc = new RectangleF(x, (Height - Ui.Sf(72)) / 2f, Ui.Sf(72), Ui.Sf(72));
            Art.Fill(g, disc, Ui.Sf(36), Ui.Surface2, Ui.Hair, Ui.Contrast ? 1.5f : 0);
            Art.Icon(g, sign, disc.X + Ui.Sf(17), disc.Y + Ui.Sf(17), Ui.Sf(38), Ui.Text);
            int left = x + Ui.S(72 + 14), y = (Height - High(g, name, more)) / 2, h = Ui.LinesHeight(g, name, Ui.F(19f, "medium"), Words, Flags);
            Ui.Draw(g, name, Ui.F(19f, "medium"), new Rectangle(left, y, Words, h + 1), Ui.Text, Flags);
            if (more.Length > 0) Ui.Draw(g, more, Ui.F(15f), new Rectangle(left, y + h, Words, Height - y - h), Ui.Faint, Flags);
        }

        protected override void OnPaint(PaintEventArgs e) { using (Mirror.Of(e.Graphics, Width)) DrawOn(e.Graphics); }

        void DrawOn(Graphics g)
        {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            End(g, Ui.S(24), "pc", From, FromMore);
            End(g, Width - Ui.S(24) - Side, "tv", To, ToMore);
            float mid = Height / 2f, a = Ui.S(24) + Side + Ui.Sf(8), b = Width - Ui.S(24) - Side - Ui.Sf(8);
            bool known = Link.Length > 0;
            using (var pen = new Pen(known ? Ui.WarmText : Ui.Faint, Ui.Sf(2.5f)) { StartCap = LineCap.Round, EndCap = LineCap.Round })
            {
                if (!known) pen.DashPattern = new[] { 1f, 3f };
                g.DrawLine(pen, a, mid, b, mid);
            }
            if (!known) return;
            using (var dot = new SolidBrush(Ui.WarmText)) foreach (float x in new[] { a, b }) g.FillEllipse(dot, x - Ui.Sf(4.5f), mid - Ui.Sf(4.5f), Ui.Sf(9), Ui.Sf(9));
            Ui.Draw(g, Link, Ui.F(15f, "medium"), new Rectangle((int)a, (int)mid - Ui.S(27), (int)(b - a), Ui.S(22)), Ui.Text,
                    TextFormatFlags.HorizontalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.SingleLine | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);
        }
    }

    // A panel that says one thing: its name, the things that there are, each in its capsule, and a sentence or two
    sealed class InfoPanel : Box
    {
        string name = "", words = "";
        readonly List<string> chips = new List<string>();
        const TextFormatFlags Flags = TextFormatFlags.Left | TextFormatFlags.WordBreak | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix;

        public InfoPanel() { AccessibleRole = AccessibleRole.StaticText; }

        public void Tell(string title, List<string> has, string text)
        {
            name = title;
            words = text;
            chips.Clear();
            chips.AddRange(has);
            AccessibleName = title + ": " + (has.Count > 0 ? L.List(has.ToArray()) + ". " : "") + text;
            Invalidate();
        }

        // From its top, the title, the capsules and the text; drawn where g is not null. The height that they take, in pixels.
        int Go(Graphics g, bool draw)
        {
            int left = Ui.S(20), y = Ui.S(16), room = Width - 2 * left;
            Font title = Ui.F(17f, "medium"), chip = Ui.F(15f, "medium"), text = Ui.F(15f);
            int h = Ui.LinesHeight(g, name, title, room, Flags);
            if (draw) Ui.Draw(g, name, title, new Rectangle(left, y, room, h + 1), Ui.Text, Flags);
            y += h + Ui.S(8);
            if (chips.Count > 0)
            {
                int x = left, tall = Ui.S(30);
                foreach (string c in chips)
                {
                    int w = Math.Min(room, Ui.OneLine(g, c, chip, PillButton.TextFlags) + Ui.S(24));
                    if (x > left && x + w > left + room) { x = left; y += tall + Ui.S(6); }
                    if (draw)
                    {
                        Art.Fill(g, new RectangleF(x, y, w, tall), tall / 2f, Ui.Surface2, Ui.Hair, Ui.Contrast ? 1.5f : 0);
                        Ui.Draw(g, c, chip, new Rectangle(x, y, w, tall), Ui.Text, PillButton.TextFlags);
                    }
                    x += w + Ui.S(6);
                }
                y += tall + Ui.S(9);
            }
            if (words.Length == 0) return y + Ui.S(8);
            h = Ui.LinesHeight(g, words, text, room, Flags);
            if (draw) Ui.Draw(g, words, text, new Rectangle(left, y, room, h + 1), Ui.Soft, Flags);
            return y + h + Ui.S(16);
        }

        public int Needed(int least) { return Math.Max(least, (int)Math.Ceiling(Go(null, false) / Ui.Scale)); }

        protected override void OnPaint(PaintEventArgs e)
        {
            e.Graphics.SmoothingMode = SmoothingMode.AntiAlias;
            using (Mirror.Of(e.Graphics, Width)) Go(e.Graphics, true);
        }
    }

    sealed class LookPage : ToolPage
    {
        readonly Strip strip = new Strip();
        readonly InfoPanel picture = new InfoPanel(), sound = new InfoPanel(), start = new InfoPanel(), depth = new InfoPanel();
        readonly Segments which = new Segments();
        readonly Box band = new Box();
        readonly Say best = new Say(), way = new Say();
        readonly PillButton prepare = new PillButton(), again = new PillButton();
        PcReading pc;           // null: it is being read
        int shown;              // the display that it is said of

        public LookPage(MainForm of) : base(of, true)
        {
            which.Visible = false;
            again.Outline = true;
            again.Sign = "refresh";
            again.Click += delegate { Shown(); };
            prepare.Click += delegate { Of.PrepareUsb(); };
            band.Outlined = false;
            band.Controls.AddRange(new Control[] { best, way, prepare });
            Controls.AddRange(new Control[] { which, again, strip, picture, sound, start, depth, band });
        }

        public override void Words()
        {
            base.Words();
            Title.Text = L.T("What you will have on this PC");
            best.Text = L.T("The best way to know is to try it.");
            way.Text = L.T("From a USB drive, neither Windows nor your disks are touched. If it is not for you, take the drive out, and that is all.");
            prepare.Text = L.T("Prepare a USB drive");
            again.Text = L.T("Look again");
            which.AccessibleName = L.T("Display");
            Say();
        }

        void Say()
        {
            var nothing = new List<string>();
            again.Enabled = pc != null;
            SeenDisplay d = pc != null && shown < pc.Displays.Count ? pc.Displays[shown] : null;
            PcView view = pc == null ? null : new PcView(pc, d);
            string wait = L.T("Looking at this PC...");
            strip.Tell(view == null ? wait : view.Graphics, view == null ? "" : L.T("This PC"), view == null ? "" : view.Link,
                       view == null ? "..." : view.Display, view == null ? "" : view.Size);
            picture.Tell(L.T("Picture"), view == null ? nothing : view.Picture, view == null ? "" : view.PictureNote);
            sound.Tell(L.T("Sound"), view == null ? nothing : view.Sound, view == null ? "" : view.SoundNote);
            start.Tell(L.T("Starting"), nothing, view == null ? "" : view.Start);
            depth.Tell("3D", nothing, view == null ? "" : view.ThreeD);
        }

        public override void Shown()
        {
            Action<PcReading> show = delegate(PcReading read)
            {
                pc = read ?? new PcReading();
                shown = 0;
                // (a TV before the monitor of the desk or the screen of the laptop: it is what Hades is for)
                for (int i = pc.Displays.Count - 1; i >= 0; --i)
                    if (!pc.Displays[i].Own && (pc.Displays[i].ByHdmi || pc.Displays[shown].Own)) shown = i;
                foreach (Control c in new List<Control>(Each(which))) c.Dispose();
                for (int i = 0; pc.Displays.Count > 1 && i < pc.Displays.Count; ++i)
                {
                    int mine = i;
                    var s = new Segment { Text = PcView.NameOf(pc.Displays[i]), Checked = i == shown, TabIndex = i };
                    s.CheckedChanged += delegate { if (s.Checked) { shown = mine; Say(); Again(); } };
                    which.Controls.Add(s);
                }
                which.Visible = pc.Displays.Count > 1;
                Say();
                Again();
            };
            if (MainForm.Test != null) { show(MainForm.Test.This); return; }
            pc = null;
            Say();
            Read(delegate { return PcReading.Now(); }, show);
        }

        static IEnumerable<Control> Each(Control of) { foreach (Control c in of.Controls) yield return c; }

        public override int Arrange(int high)
        {
            again.Font = prepare.Font = Ui.F(16f, "medium");
            int aw = (int)Math.Ceiling(Ui.ButtonWidth(again) / Ui.Scale), y = Head(Whole - aw - 16) + 14;
            MainForm.R(again, Whole - aw, 1, aw, 42);
            if (which.Visible)
            {
                which.BackColor = Ui.Surface;
                foreach (Control c in which.Controls) c.Font = Ui.F(15f, "medium");
                which.Height = Ui.S(48);
                Mirror.Put(which, 0, Ui.S(y), which.Arrange(Ui.S(Whole)), Ui.S(48));
                y += 48 + 12;
            }
            strip.BackColor = Ui.Surface;
            MainForm.R(strip, 0, y, Whole, 104);
            int tall = strip.Needed(104);
            MainForm.R(strip, 0, y, Whole, tall);
            y += tall + 12;

            // the four panels, two and two; and what is left of the page is theirs
            const int half = (Whole - 12) / 2;
            band.BackColor = Ui.FirstLight;
            best.Font = Ui.F(17f, "semi");
            way.Font = Ui.F(15f);
            best.ForeColor = way.ForeColor = Ui.Contrast ? Ui.Text : Color.Black;
            best.BackColor = way.BackColor = Ui.Contrast ? Ui.Back : Ui.FirstLight;
            if (Ui.Contrast) band.BackColor = Ui.Back;
            band.Outlined = Ui.Contrast;
            prepare.BackColor = Ui.Contrast ? Ui.Primary : Color.Black;
            prepare.ForeColor = Ui.Contrast ? Ui.PrimaryText : Color.White;
            int pw = (int)Math.Ceiling(Ui.ButtonWidth(prepare) / Ui.Scale) + 8, inner = Whole - 20 - 20 - pw - 20;
            int foot = MainForm.T(way, 20, MainForm.T(best, 20, 14, inner) + 1, inner) + 14;
            MainForm.R(prepare, Whole - 20 - pw, (foot - 46) / 2, pw, 46);

            InfoPanel[][] rows = { new[] { picture, sound }, new[] { start, depth } };
            var needs = new int[2];
            for (int r = 0; r < 2; ++r)
                foreach (InfoPanel p in rows[r])
                {
                    p.BackColor = Ui.Surface;
                    MainForm.R(p, 0, 0, half, 10);
                    needs[r] = Math.Max(needs[r], p.Needed(r == 0 ? 130 : 84));
                }
            int need = y + needs[0] + 12 + needs[1] + 12 + foot, spare = Math.Max(0, high - need);
            for (int r = 0; r < 2; ++r)
            {
                int h = needs[r] + (r == 0 ? spare - spare / 3 : spare / 3);
                MainForm.R(rows[r][0], 0, y, half, h);
                MainForm.R(rows[r][1], half + 12, y, half, h);
                y += h + 12;
            }
            MainForm.R(band, 0, y, Whole, foot);
            return need;
        }
    }
}
