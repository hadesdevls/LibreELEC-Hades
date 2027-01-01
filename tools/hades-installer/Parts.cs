// LibreELEC Hades installer for Windows: the parts that its windows are made of (panels, buttons, cards, the eclipse of the progress).
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;

namespace Hades.Installer
{
    // Each part that is pressed or chosen is a control of Windows of that kind (a button, a check box, a radio button, a list) that only
    // draws itself: the keyboard, the names that a screen reader says and the states come from Windows, not from here.

    // The drawings: line icons on a grid of 24, and the drives.
    static class Art
    {
        // One stroke for each item: L a line through its points; R a rounded rectangle (x y width height radius); E a circle (centre,
        // radius); A an arc (centre, radius, start, sweep, in degrees); B a curve (four points); D a point
        static readonly Dictionary<string, string> icons = new Dictionary<string, string>
        {
            { "install", "L 12 3.5 12 13.5;L 8 9.5 12 13.5 16 9.5;L 4 14.5 4 17.5;A 7 17.5 3 180 -90;L 7 20.5 17 20.5;A 17 17.5 3 90 -90;L 20 17.5 20 14.5" },
            { "tools", "L 4 7 13 7;L 18 7 20 7;L 4 17 6 17;L 11 17 20 17;E 15.5 7 2.5;E 8.5 17 2.5" },
            { "restart", "L 12 3.5 12 10.5;A 12 12.5 8 231 -282" },
            { "past", "A 12 12 7.5 220 -290;L 5.8 3.8 6 7.6 9.8 7.2;L 12 8.4 12 12.2 14.6 13.6" },
            { "globe", "E 12 12 8.5;L 3.5 12 20.5 12;B 12 3.5 17 8.5 17 15.5 12 20.5;B 12 20.5 7 15.5 7 8.5 12 3.5" },
            { "usb", "R 3.5 8 12 8 2.5;L 15.5 9.7 20.5 9.7 20.5 14.3 15.5 14.3" },
            { "disk", "R 3.5 5.5 17 13 3;L 7.5 14.5 11.5 14.5;D 16.5 14.5" },
            { "ok", "L 5 12.5 9.6 17.1 19 7.5" },
            { "shield", "L 12 20.5 12 20.5;B 5 11.5 5 15.8 8 18.9 12 20.5;B 12 20.5 16 18.9 19 15.8 19 11.5;L 5 11.5 5 6 12 3.5 19 6 19 11.5;L 9 12 11.2 14.2 15 10.3" },
            { "file", "R 4.5 3.5 15 17 3;L 8.5 9 15.5 9;L 8.5 12.5 15.5 12.5;L 8.5 16 12.5 16" },
            { "pulse", "L 3.5 12 7.5 12 10 6 14 18 16.5 12 20.5 12" },
            { "note", "E 12 12 8.5;L 12 7.8 12 12.8;D 12 16" },
            { "next", "L 9.5 6 15.5 12 9.5 18" },
            { "back", "L 14.5 6 8.5 12 14.5 18" },
            { "pc", "R 6 3 12 18 3;L 9.5 7 14.5 7;D 12 16.5" },
            { "tv", "R 3 5 18 12 2.5;L 8.5 20 15.5 20" },
            { "phone", "R 7 3 10 18 2.6;L 10.8 17.8 13.2 17.8" },
            { "clock", "E 12 12 8.5;L 12 7.2 12 12 15.2 13.9" },
            { "remove", "L 4.5 7 19.5 7;L 9 7 9 4.5 15 4.5 15 7;L 6.5 7 7.5 19.5 16.5 19.5 17.5 7;L 10.5 11 10.8 16;L 13.5 11 13.2 16" },
            { "speed", "A 12 14.5 8.5 170 200;L 12 14.5 15.5 9.5;D 12 14.5" },
            { "sound", "L 4 9.5 4 14.5 7.5 14.5 12 18.5 12 5.5 7.5 9.5 4 9.5;A 12 12 4.5 -50 100;A 12 12 8 -50 100" },
            { "refresh", "A 12 12 7.5 -40 290;L 18.2 3.8 18 7.6 14.2 7.2" },
            { "eye", "B 3 12 7.5 5 16.5 5 21 12;B 21 12 16.5 19 7.5 19 3 12;E 12 12 2.8" },
            { "wifi", "A 12 18.5 14 -132 84;A 12 18.5 9 -132 84;A 12 18.5 4.5 -132 84;D 12 18" },
            { "ready", "L 4 6.5 5.8 8.3 9 4.8;L 12.5 6.5 20 6.5;L 4 12.5 5.8 14.3 9 10.8;L 12.5 12.5 20 12.5;L 12.5 18.5 20 18.5;D 6.5 18.5" },
            { "film", "R 3.5 5 17 14 3;L 10.2 9 15.2 12 10.2 15 10.2 9" },
            { "move", "R 2.5 6.5 7 11 2.2;L 12 12 21 12;L 17.4 8.4 21 12 17.4 15.6" },
            { "copy", "R 3.5 8 12 12.5 2.5;L 8 4 17.5 4;A 17.5 7 3 -90 90;L 20.5 7 20.5 16" },
            { "less", "L 6.5 12 17.5 12" },
            { "more", "L 12 6.5 12 17.5;L 6.5 12 17.5 12" }
        };

        // Those that say a direction, or stand for lines of words: they turn round in the languages that are written from right to left
        static readonly string[] turns = { "next", "back", "move", "ready", "file", "sound" };

        public static void Icon(Graphics g, string name, float x, float y, float size, Color c)
        {
            string what;
            if (name == null || !icons.TryGetValue(name, out what)) return;
            GraphicsState before;
            if (Array.IndexOf(turns, name) >= 0) before = g.Save();
            else x = Mirror.Still(g, x, size, out before);
            g.SmoothingMode = SmoothingMode.AntiAlias;
            float k = size / 24f;
            using (var pen = new Pen(c, 1.6f * k) { StartCap = LineCap.Round, EndCap = LineCap.Round, LineJoin = LineJoin.Round })
                foreach (string stroke in what.Split(';'))
                {
                    string[] w = stroke.Split(' ');
                    var n = new float[w.Length - 1];
                    for (int i = 0; i < n.Length; ++i) n[i] = float.Parse(w[i + 1], System.Globalization.CultureInfo.InvariantCulture) * k;
                    var p = new PointF[n.Length / 2];
                    for (int i = 0; i < p.Length; ++i) p[i] = new PointF(x + n[2 * i], y + n[2 * i + 1]);
                    switch (w[0])
                    {
                        case "L": g.DrawLines(pen, p); break;
                        case "B": g.DrawBezier(pen, p[0], p[1], p[2], p[3]); break;
                        case "R": using (GraphicsPath r = Ui.Round(new RectangleF(p[0].X, p[0].Y, n[2], n[3]), n[4])) g.DrawPath(pen, r); break;
                        case "E": g.DrawEllipse(pen, p[0].X - n[2], p[0].Y - n[2], 2 * n[2], 2 * n[2]); break;
                        case "A": g.DrawArc(pen, p[0].X - n[2], p[0].Y - n[2], 2 * n[2], 2 * n[2], n[3] / k, n[4] / k); break;
                        case "D": using (var b = new SolidBrush(c)) g.FillEllipse(b, p[0].X - 1.1f * k, p[0].Y - 1.1f * k, 2.2f * k, 2.2f * k); break;
                    }
                }
            g.Restore(before);
        }

        // A drive in a box of 74 by 50 at that scale: a USB stick, or a disk with the eclipse on it
        public static void Drive(Graphics g, bool stick, float x, float y, float k)
        {
            GraphicsState before;
            x = Mirror.Still(g, x, 74 * k, out before);
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.TranslateTransform(x, y);
            g.ScaleTransform(k, k);
            if (stick)
            {
                using (GraphicsPath p = Ui.Round(new RectangleF(48, 15, 21, 20), 2))
                using (var b = new LinearGradientBrush(new RectangleF(48, 14, 21, 22), Color.FromArgb(241, 242, 245), Color.FromArgb(143, 148, 159), 90f))
                    g.FillPath(b, p);
                using (var b = new SolidBrush(Color.FromArgb(51, 54, 61)))
                {
                    g.FillRectangle(b, 57, 20, 4, 3);
                    g.FillRectangle(b, 57, 27, 4, 3);
                }
                using (GraphicsPath p = Ui.Round(new RectangleF(5, 10, 46, 30), 9))
                using (var b = new LinearGradientBrush(new RectangleF(5, 9, 46, 32), Color.FromArgb(86, 91, 103), Color.FromArgb(35, 38, 45), 90f))
                    g.FillPath(b, p);
                using (var pen = new Pen(Color.FromArgb(80, 255, 255, 255), 1.5f) { StartCap = LineCap.Round, EndCap = LineCap.Round }) g.DrawLine(pen, 14, 12.5f, 42, 12.5f);
                using (var b = new SolidBrush(Ui.FirstLight)) g.FillEllipse(b, 11.5f, 22.5f, 5, 5);
            }
            else
            {
                using (GraphicsPath p = Ui.Round(new RectangleF(8, 5, 58, 40), 8))
                using (var b = new LinearGradientBrush(new RectangleF(7, 4, 60, 42), Color.FromArgb(93, 98, 110), Color.FromArgb(30, 32, 38), 40f))
                    g.FillPath(b, p);
                using (var pen = new Pen(Color.FromArgb(80, 255, 255, 255), 1.5f) { StartCap = LineCap.Round, EndCap = LineCap.Round }) g.DrawLine(pen, 16, 8, 58, 8);
                using (var b = new SolidBrush(Color.FromArgb(8, 8, 10))) g.FillEllipse(b, 28, 16, 18, 18);
                using (var pen = new Pen(Color.FromArgb(223, 226, 234), 1.6f)) g.DrawEllipse(pen, 28, 16, 18, 18);
                using (var b = new SolidBrush(Ui.FirstLight)) g.FillEllipse(b, 41.5f, 16.5f, 4, 4);
            }
            g.Restore(before);
        }

        // The mark, small: the black disc, its ring of light and the point where the light breaks through
        public static void Mark(Graphics g, float cx, float cy, float r)
        {
            GraphicsState before;
            cx = Mirror.Still(g, cx, 0, out before);
            g.SmoothingMode = SmoothingMode.AntiAlias;
            float glow = r * 1.8f;
            using (var path = new GraphicsPath())
            {
                path.AddEllipse(cx - glow, cy - glow, 2 * glow, 2 * glow);
                using (var b = new PathGradientBrush(path))
                {
                    // (from the edge of the light to the disc)
                    Color light = Ui.Dark ? Color.FromArgb(190, 200, 225) : Color.FromArgb(120, 110, 90);
                    b.InterpolationColors = new ColorBlend
                    {
                        Colors = new[] { Color.FromArgb(0, light), Color.FromArgb(22, light), Color.FromArgb(70, light), Color.FromArgb(70, light) },
                        Positions = new[] { 0f, 0.25f, 0.45f, 1f }
                    };
                    g.FillPath(b, path);
                }
            }
            using (var b = new SolidBrush(Color.FromArgb(5, 5, 6))) g.FillEllipse(b, cx - r - 0.5f, cy - r - 0.5f, 2 * r + 1, 2 * r + 1);
            float t = Math.Max(1.4f, r * 0.085f), inner = r - t / 2;
            using (var pen = new Pen(Color.FromArgb(247, 246, 242), t)) g.DrawEllipse(pen, cx - inner, cy - inner, 2 * inner, 2 * inner);
            float px = cx + r * 0.70f, py = cy - r * 0.64f, bead = r * 0.42f;
            using (var path = new GraphicsPath())
            {
                path.AddEllipse(px - bead, py - bead, 2 * bead, 2 * bead);
                using (var b = new PathGradientBrush(path))
                {
                    b.InterpolationColors = new ColorBlend
                    {
                        Colors = new[] { Color.FromArgb(0, Ui.FirstLight), Color.FromArgb(235, Ui.FirstLight), Color.White },
                        Positions = new[] { 0f, 0.5f, 1f }
                    };
                    g.FillPath(b, path);
                }
            }
            g.Restore(before);
        }

        // The ring around the control that has the keyboard, inside its bounds; what it draws then leaves it room (FocusRoom)
        public static float FocusRoom { get { return Ui.Sf(5); } }

        public static void Focus(Graphics g, float w, float h, float radius)
        {
            float t = Ui.Sf(3);
            using (GraphicsPath p = Ui.Round(new RectangleF(t / 2, t / 2, w - t - 0.5f, h - t - 0.5f), radius))
            using (var pen = new Pen(Ui.Focus, t))
                g.DrawPath(pen, p);
        }

        public static void Fill(Graphics g, RectangleF r, float radius, Color fill, Color line, float width)
        {
            using (GraphicsPath p = Ui.Round(r, radius))
            using (var b = new SolidBrush(fill)) g.FillPath(b, p);
            if (width <= 0) return;
            r.Inflate(-width / 2, -width / 2);
            using (GraphicsPath p = Ui.Round(r, Math.Max(1, radius - width / 2)))
            using (var pen = new Pen(line, width)) g.DrawPath(pen, p);
        }

        // The colour of what a control lies on: what its corners show
        public static Color Under(Control c) { return c.Parent != null ? c.Parent.BackColor : Ui.Back; }

        // A drive as a card: what it is, what it holds, its serial number (the same in every list and question)
        public static void Disk(Graphics g, RectangleF r, DiskInfo d, bool chosen, bool keyboard)
        {
            using (Mirror.Of(g, r.Width, r.X)) DiskOn(g, r, d, chosen, keyboard);
        }

        static void DiskOn(Graphics g, RectangleF r, DiskInfo d, bool chosen, bool keyboard)
        {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            Fill(g, r, Ui.Sf(20), Ui.Surface2, chosen ? Ui.Primary : Ui.Hair, chosen ? Ui.Sf(3) : Ui.Contrast ? 1 : 0);
            if (keyboard)
            {
                RectangleF inner = r;
                inner.Inflate(-Ui.Sf(5), -Ui.Sf(5));
                using (GraphicsPath p = Ui.Round(inner, Ui.Sf(16)))
                using (var pen = new Pen(Ui.Focus, Ui.Sf(2))) g.DrawPath(pen, p);
            }
            Drive(g, d.Stick, r.X + Ui.Sf(12), r.Y + (r.Height - Ui.Sf(50)) / 2, Ui.Scale);
            // (PreserveGraphicsTranslateTransform: a row of the list is drawn on a surface that starts where the row does)
            const TextFormatFlags flags = TextFormatFlags.Left | TextFormatFlags.NoPadding | TextFormatFlags.EndEllipsis | TextFormatFlags.SingleLine |
                                          TextFormatFlags.NoPrefix | TextFormatFlags.PreserveGraphicsTranslateTransform;
            int x = (int)(r.X + Ui.Sf(100)), w = (int)(r.Right - Ui.Sf(16)) - x, y = (int)r.Y;
            if (d.HasHades)
            {
                // Translators: a small mark on the card of a drive that has LibreELEC Hades already; the name of the system, the same in every language
                string tag = "Hades";
                Font f = Ui.F(14f, "medium");
                int tw = Ui.OneLine(g, tag, f, flags) + Ui.S(22);
                var at = new RectangleF(r.Right - Ui.Sf(16) - tw, y + Ui.Sf(7), tw, Ui.Sf(24)); // (over the second line, which goes under it)
                Fill(g, at, at.Height / 2, Ui.Quiet, Ui.Hair, Ui.Contrast ? 1 : 0);
                Mirror.Text(g, tag, f, Rectangle.Round(at), Ui.Text, TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter |
                                      TextFormatFlags.NoPadding | TextFormatFlags.PreserveGraphicsTranslateTransform);
                w -= tw + Ui.S(10);
            }
            string size = Words.Size(d.Size);
            Font big = Ui.F(17f, "medium"), small = Ui.F(15f);
            int sw = Ui.OneLine(g, size, small, flags), nw = Math.Min(Ui.OneLine(g, d.ShownName, big, flags), w - sw - Ui.S(8));
            Ui.Draw(g, d.ShownName, big, new Rectangle(x, y + Ui.S(9), nw, Ui.S(25)), Ui.Text, flags);
            Ui.Draw(g, size, small, new Rectangle(x + nw + Ui.S(8), y + Ui.S(11), sw + 2, Ui.S(23)), Ui.Faint, flags);
            Ui.Draw(g, d.OnCard, small, new Rectangle(x, y + Ui.S(31), (int)(r.Right - Ui.Sf(16)) - x, Ui.S(23)), Ui.Soft, flags);
            Ui.Draw(g, MainForm.SerialLine(d), Ui.F(13.5f), new Rectangle(x, y + Ui.S(52), (int)(r.Right - Ui.Sf(16)) - x, Ui.S(21)), Ui.Faint, flags);
        }
    }

    // Words: a label that draws the letters that the typeface of the window has not with one that has them
    class Say : Label
    {
        public const TextFormatFlags Flags = TextFormatFlags.WordBreak | TextFormatFlags.TextBoxControl | TextFormatFlags.NoPrefix;
        public const TextFormatFlags Line = TextFormatFlags.SingleLine | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix;
        public bool Cut;        // one line, which ends in "..." where it does not fit
        public bool Fixed;      // it stays at the left of its place in every language (a unit after its number)
        public Say() { UseMnemonic = false; }

        protected override void OnPaint(PaintEventArgs e)
        {
            if (Text.Length == 0) return;
            var r = new Rectangle(Padding.Left, Padding.Top, ClientSize.Width - Padding.Horizontal, ClientSize.Height - Padding.Vertical);
            TextFormatFlags flags = (Cut ? Line : Flags) | (TextAlign == ContentAlignment.MiddleCenter || TextAlign == ContentAlignment.TopCenter ? TextFormatFlags.HorizontalCenter
                                                                                                                                              : TextFormatFlags.Left);
            if (Fixed) TextRenderer.DrawText(e.Graphics, Text, Ui.For(Text, Font), r, ForeColor, flags);
            else using (Mirror.Of(e.Graphics, ClientSize.Width)) Mirror.Text(e.Graphics, Text, Ui.For(Text, Font), r, ForeColor, flags);
        }
    }

    // A panel with round corners, on whatever its parent is
    class Box : Panel
    {
        public int Radius = 28;
        public bool Outlined = true;

        public Box()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
        }

        protected override void OnPaintBackground(PaintEventArgs e)
        {
            e.Graphics.Clear(Art.Under(this));
            Draw(e.Graphics);
        }

        public void Draw(Graphics g)
        {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            Art.Fill(g, new RectangleF(0, 0, Width - 0.5f, Height - 0.5f), Ui.Sf(Radius), BackColor, Ui.Hair, Outlined ? Ui.Sf(1.5f) : 0);
        }
    }

    // The buttons: a capsule. The colour is the BackColor that the window sets, the text the ForeColor; Outline: a quiet one.
    sealed class PillButton : Button
    {
        bool hover, down;
        public bool Outline;
        public bool OnBlack;    // on a black panel
        public string Sign;     // the name of an icon before the words (Art.Icon), or alone where there are none
        public const TextFormatFlags TextFlags = TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis |
                                                 TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix;

        public PillButton()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true);
            FlatStyle = FlatStyle.Flat;
            FlatAppearance.BorderSize = 0;
            UseMnemonic = false;
        }

        protected override void OnMouseEnter(EventArgs e) { hover = true; Invalidate(); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { hover = down = false; Invalidate(); base.OnMouseLeave(e); }
        protected override void OnMouseDown(MouseEventArgs e) { down = true; Invalidate(); base.OnMouseDown(e); }
        protected override void OnMouseUp(MouseEventArgs e) { down = false; Invalidate(); base.OnMouseUp(e); }
        protected override void OnEnabledChanged(EventArgs e) { Invalidate(); base.OnEnabledChanged(e); }

        protected override void OnPaint(PaintEventArgs e) { using (Mirror.Of(e.Graphics, Width)) DrawOn(e.Graphics); }

        void DrawOn(Graphics g)
        {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.Clear(OnBlack ? Ui.Hero : Art.Under(this));
            Color quiet = OnBlack ? Ui.HeroQuiet : Ui.Quiet, over = OnBlack ? Ui.HeroQuietHover : Ui.QuietHover;
            Color fill = Outline ? (Enabled && hover ? over : quiet) : !Enabled ? (OnBlack ? Ui.HeroQuiet : Ui.Disabled)
                       : hover ? Ui.Blend(BackColor, OnBlack || Ui.Dark ? Color.Black : Color.White, 0.12f) : BackColor;
            Color ink = !Enabled ? Ui.DisabledText : Outline ? (OnBlack ? Ui.HeroText : Ui.Text) : ForeColor;
            if (Enabled && down) fill = Ui.Blend(fill, ink, 0.10f);
            bool ring = Focused && ShowFocusCues;
            float room = ring ? Art.FocusRoom : 0;
            var r = new RectangleF(room, room, Width - 0.5f - 2 * room, Height - 0.5f - 2 * room);
            Art.Fill(g, r, r.Height / 2, fill, Ui.Hair, Ui.Contrast ? 1.5f : 0);
            if (ring) Art.Focus(g, Width, Height, Height / 2f);
            float icon = Ui.Sf(22);
            if (Sign != null && Text.Length == 0) { Art.Icon(g, Sign, (Width - icon) / 2, (Height - icon) / 2, icon, ink); return; }
            // (18 at each side; where the button is too narrow for that, up to half of it goes to the words before they take two lines)
            int side = Sign != null ? Ui.S(18) : Math.Max(Ui.S(9), Math.Min(Ui.S(18), (Width - Ui.OneLine(g, Text, Font, TextFlags)) / 2));
            var words = new Rectangle(side, 0, Width - 2 * side, Height);
            if (Sign != null)
            {
                int w = Math.Min(Ui.OneLine(g, Text, Font, TextFlags), words.Width - Ui.S(31));
                float x = (Width - w - Ui.Sf(31)) / 2;
                Art.Icon(g, Sign, x, (Height - icon) / 2, icon, ink);
                words = new Rectangle((int)(x + Ui.Sf(31)), 0, w + Ui.S(2), Height);
            }
            // (on one line; a translation that does not fit there goes on two where the button is tall enough: Ui.Folds)
            Ui.DrawFolded(g, Text, Font, words, ink, TextFlags);
        }
    }

    // A place of the bar at the left: an icon over its name
    sealed class RailButton : Button
    {
        bool hover, here;
        public string Sign;

        public RailButton()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true);
            FlatStyle = FlatStyle.Flat;
            FlatAppearance.BorderSize = 0;
            UseMnemonic = false;
        }

        // Whether what is on show is of this place (a screen reader is told that the button is pressed)
        public bool Here { get { return here; } set { if (here != value) { here = value; Invalidate(); } } }

        protected override AccessibleObject CreateAccessibilityInstance() { return new Spoken(this); }

        sealed class Spoken : ButtonBaseAccessibleObject
        {
            readonly RailButton of;
            public Spoken(RailButton of) : base(of) { this.of = of; }
            public override AccessibleStates State { get { return base.State | (of.here ? AccessibleStates.Pressed : 0); } }
        }

        protected override void OnMouseEnter(EventArgs e) { hover = true; Invalidate(); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { hover = false; Invalidate(); base.OnMouseLeave(e); }
        protected override void OnEnabledChanged(EventArgs e) { Invalidate(); base.OnEnabledChanged(e); }

        const TextFormatFlags NameFlags = TextFormatFlags.HorizontalCenter | TextFormatFlags.WordBreak | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix;

        // How tall (unscaled) it has to be for its name at its width
        public int Needed(int least)
        {
            return Math.Max(least, (int)Math.Ceiling(NameHeight(null) / Ui.Scale) + 44);
        }

        int NameHeight(IDeviceContext g)
        {
            var room = new Size(Width - Ui.S(8), int.MaxValue);
            Font f = Ui.For(Text, Ui.F(14f, here ? "medium" : ""));
            return g != null ? TextRenderer.MeasureText(g, Text, f, room, NameFlags).Height : TextRenderer.MeasureText(Text, f, room, NameFlags).Height;
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.Clear(Art.Under(this));
            bool ring = Focused && ShowFocusCues;
            float room = ring ? Art.FocusRoom : 0;
            var r = new RectangleF(room, room, Width - 0.5f - 2 * room, Height - 0.5f - 2 * room);
            if (here || hover && Enabled) Art.Fill(g, r, Ui.Sf(24), here ? Ui.Primary : Ui.Quiet, Ui.Hair, 0);
            if (ring) Art.Focus(g, Width, Height, Ui.Sf(24));
            Color ink = here ? Ui.PrimaryText : Enabled ? Ui.Soft : Ui.DisabledText;
            int name = NameHeight(g);
            float icon = Ui.Sf(22), top = (Height - icon - Ui.Sf(5) - name) / 2;
            Art.Icon(g, Sign, (Width - icon) / 2, top, icon, ink);
            Ui.Draw(g, Text, Ui.F(14f, here ? "medium" : ""), new Rectangle(Ui.S(4), (int)(top + icon + Ui.Sf(5)), Width - Ui.S(8), name + 2), ink, NameFlags);
        }
    }

    // One of a few places to choose from, side by side in a capsule (Segments)
    sealed class Segment : RadioButton
    {
        public string Sign;
        public const TextFormatFlags TextFlags = PillButton.TextFlags;

        public Segment()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true);
            UseMnemonic = false;
        }

        protected override void OnEnabledChanged(EventArgs e) { Invalidate(); base.OnEnabledChanged(e); }

        public int Needed { get { return Ui.OneLine(null, Text, Font, TextFlags) + Ui.S(Sign != null ? 34 + 30 : 34); } }

        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            // (the capsule that holds it, on what that is on: its round ends pass behind the corners of this one)
            var capsule = Parent as Box;
            g.Clear(Art.Under(capsule ?? (Control)this));
            if (capsule != null)
            {
                g.TranslateTransform(-Left, -Top);
                capsule.Draw(g);
                g.ResetTransform();
            }
            using (Mirror.Of(g, Width)) DrawOn(g);
        }

        // The arrows of the keyboard go to the one at that side
        protected override bool ProcessDialogKey(Keys k)
        {
            return base.ProcessDialogKey(!Mirror.On ? k : k == Keys.Left ? Keys.Right : k == Keys.Right ? Keys.Left : k);
        }

        void DrawOn(Graphics g)
        {
            bool ring = Focused && ShowFocusCues;
            float room = ring ? Art.FocusRoom : 0;
            var r = new RectangleF(room, room, Width - 0.5f - 2 * room, Height - 0.5f - 2 * room);
            if (Checked) Art.Fill(g, r, r.Height / 2, Enabled ? Ui.Primary : Ui.Off, Ui.Hair, 0);
            if (ring) Art.Focus(g, Width, Height, Height / 2f);
            Color ink = Checked && Enabled ? Ui.PrimaryText : Enabled ? Ui.Soft : Ui.DisabledText;
            float icon = Ui.Sf(22);
            int w = Math.Min(Ui.OneLine(g, Text, Font, TextFlags), Width - Ui.S(Sign != null ? 34 + 30 : 20));
            float x = (Width - w - (Sign != null ? Ui.Sf(30) : 0)) / 2;
            if (Sign != null) { Art.Icon(g, Sign, x, (Height - icon) / 2, icon, ink); x += Ui.Sf(30); }
            Ui.Draw(g, Text, Font, new Rectangle((int)x, 0, w + Ui.S(2), Height), ink, TextFlags);
        }
    }

    // The capsule that holds the segments: as wide as they need
    sealed class Segments : Box
    {
        public Segments() { Radius = 24; }

        // Its segments one after another from its left, 40 high in a box of 48; the width that they take (pixels). most: the most that they
        // have; where they need more, each has the same part of it, and a name that does not fit there is cut.
        public int Arrange(int most = int.MaxValue)
        {
            int x = Ui.S(4), need = 0;
            foreach (Control c in Controls) if (c is Segment) need += ((Segment)c).Needed;
            foreach (Control c in Controls)
            {
                var s = c as Segment;
                if (s == null) continue;
                s.BackColor = BackColor;
                Mirror.Put(s, x, Ui.S(4), need + Ui.S(8) > most ? (most - Ui.S(8)) / Controls.Count : s.Needed, Height - Ui.S(8));
                x += s.Width;
            }
            return x + Ui.S(4);
        }
    }

    // Something that is on or off: its name, what it means, and the switch at its right
    sealed class ThemedCheck : CheckBox
    {
        string detail = "";
        // (TextBoxControl: a path, which has no spaces, goes on in the next line)
        const TextFormatFlags Flags = TextFormatFlags.Left | TextFormatFlags.WordBreak | TextFormatFlags.TextBoxControl | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix;

        public ThemedCheck()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            UseMnemonic = false;
        }

        // The words under the name (a screen reader says them after it)
        public string Detail
        {
            get { return detail; }
            set { if (detail != value) { detail = value; AccessibleDescription = value; Invalidate(); } }
        }

        protected override void OnEnabledChanged(EventArgs e) { Invalidate(); base.OnEnabledChanged(e); }

        int Room { get { return Width - Ui.S(58 + 18 + 6); } }

        static int High(IDeviceContext g, string text, Font f, int width)
        {
            if (string.IsNullOrEmpty(text)) return 0;
            f = Ui.For(text, f);
            var room = new Size(width, int.MaxValue);
            return g != null ? TextRenderer.MeasureText(g, text, f, room, Flags).Height : TextRenderer.MeasureText(text, f, room, Flags).Height;
        }

        // How tall (unscaled) it has to be for its words at its width
        public int Needed(int least)
        {
            return Math.Max(least, (int)Math.Ceiling((High(null, Text, Font, Room) + High(null, detail, Ui.F(15f), Room)) / Ui.Scale) + 12);
        }

        protected override void OnPaint(PaintEventArgs e) { using (Mirror.Of(e.Graphics, Width)) DrawOn(e.Graphics); }

        void DrawOn(Graphics g)
        {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.Clear(Art.Under(this));
            int left = Ui.S(6), name = High(g, Text, Font, Room), more = High(g, detail, Ui.F(15f), Room), y = (Height - name - more) / 2;
            Ui.Draw(g, Text, Font, new Rectangle(left, y, Room, name + 1), Enabled ? Ui.Text : Ui.DisabledText, Flags);
            if (more > 0) Ui.Draw(g, detail, Ui.F(15f), new Rectangle(left, y + name, Room, more + 1), Enabled ? Ui.Faint : Ui.DisabledText, Flags);
            float w = Ui.Sf(58), h = Ui.Sf(34), knob = Ui.Sf(26), gap = Ui.Sf(4), x = Width - w - Ui.Sf(6), top = (Height - h) / 2;
            Color track = Checked ? Ui.On : Ui.Off, dot = Checked ? Ui.OnKnob : Ui.OffKnob;
            if (!Enabled) { track = Ui.Blend(track, Art.Under(this), 0.55f); dot = Ui.Blend(dot, Art.Under(this), 0.35f); }
            Art.Fill(g, new RectangleF(x, top, w, h), h / 2, track, Ui.Hair, Ui.Contrast ? 1.5f : 0);
            using (var b = new SolidBrush(dot)) g.FillEllipse(b, Checked ? x + w - gap - knob : x + gap, top + gap, knob, knob);
            if (Focused && ShowFocusCues) Art.Focus(g, Width, Height, Ui.Sf(18));
        }
    }

    // One of two ways to do something, as a card: its name and what it means, with an outline on the one that is chosen
    sealed class ThemedRadio : RadioButton
    {
        string detail = "";
        const TextFormatFlags Flags = TextFormatFlags.Left | TextFormatFlags.WordBreak | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix;

        public ThemedRadio()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            UseMnemonic = false;
        }

        public string Detail
        {
            get { return detail; }
            set { if (detail != value) { detail = value; AccessibleDescription = value; Invalidate(); } }
        }

        protected override void OnEnabledChanged(EventArgs e) { Invalidate(); base.OnEnabledChanged(e); }

        static int High(IDeviceContext g, string text, Font f, int width)
        {
            if (string.IsNullOrEmpty(text)) return 0;
            var room = new Size(width, int.MaxValue);
            return g != null ? TextRenderer.MeasureText(g, text, f, room, Flags).Height : TextRenderer.MeasureText(text, f, room, Flags).Height;
        }

        public int Needed(int least)
        {
            int room = Width - Ui.S(32);
            return Math.Max(least, (int)Math.Ceiling((High(null, Text, Font, room) + High(null, detail, Ui.F(14f), room)) / Ui.Scale) + 18);
        }

        protected override void OnPaint(PaintEventArgs e) { using (Mirror.Of(e.Graphics, Width)) DrawOn(e.Graphics); }

        void DrawOn(Graphics g)
        {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.Clear(Art.Under(this));
            Art.Fill(g, new RectangleF(0, 0, Width - 0.5f, Height - 0.5f), Ui.Sf(18), Ui.Surface2,
                     Checked ? (Enabled ? Ui.Primary : Ui.Off) : Ui.Hair, Checked ? Ui.Sf(3) : Ui.Contrast ? 1 : 0);
            if (Focused && ShowFocusCues)
                using (GraphicsPath p = Ui.Round(new RectangleF(Ui.Sf(5), Ui.Sf(5), Width - Ui.Sf(10) - 0.5f, Height - Ui.Sf(10) - 0.5f), Ui.Sf(14)))
                using (var pen = new Pen(Ui.Focus, Ui.Sf(2))) g.DrawPath(pen, p);
            int room = Width - Ui.S(32), name = High(g, Text, Font, room), more = High(g, detail, Ui.F(14f), room), y = (Height - name - more) / 2;
            Ui.Draw(g, Text, Font, new Rectangle(Ui.S(16), y, room, name + 1), Enabled ? Ui.Text : Ui.DisabledText, Flags);
            if (more > 0) Ui.Draw(g, detail, Ui.F(14f), new Rectangle(Ui.S(16), y + name, room, more + 1), Enabled ? Ui.Faint : Ui.DisabledText, Flags);
        }
    }

    // The list of the drives: a list of Windows whose rows are cards
    sealed class DriveList : ListBox
    {
        public const int Row = 84, Card = 76; // unscaled

        public DriveList()
        {
            DrawMode = DrawMode.OwnerDrawFixed;
            IntegralHeight = false;
            BorderStyle = BorderStyle.None;
        }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            Ui.DarkScroll(this);
        }

        protected override void OnDrawItem(DrawItemEventArgs e)
        {
            if (e.Index < 0 || e.Index >= Items.Count) return;
            var d = Items[e.Index] as DiskInfo;
            if (d == null || e.Bounds.Width <= 0 || e.Bounds.Height <= 0) return;
            // (drawn aside and put there whole: a row that changes does not blink)
            using (BufferedGraphics buffer = BufferedGraphicsManager.Current.Allocate(e.Graphics, e.Bounds))
            {
                buffer.Graphics.Clear(BackColor);
                Rectangle b = e.Bounds;
                bool chosen = (e.State & DrawItemState.Selected) != 0;
                Art.Disk(buffer.Graphics, new RectangleF(b.X, b.Y, b.Width - 1, Ui.Sf(Card)), d, chosen,
                         chosen && Focused && ShowFocusCues && (e.State & DrawItemState.NoFocusRect) == 0);
                buffer.Render();
            }
        }
    }

    // One line of a black panel
    sealed class HeroLine
    {
        public string Sign, Text;
        public bool Warm;       // said in the warm colour: what has to be known before the button is pressed
        public HeroLine(string sign, string text, bool warm = false) { Sign = sign; Text = text; Warm = warm; }
    }

    // The black panel with the eclipse: what is going to happen, in words, next to the button that does it. Its controls are put at its
    // foot by the window; what it says goes above them.
    sealed class Hero : Panel
    {
        public string Title = "";
        public List<HeroLine> Lines = new List<HeroLine>();
        public int Foot = 20;           // (unscaled) where its words end, from the bottom of the panel
        public float DiscY = 127, DiscRadius = 80; // (unscaled) the eclipse, in the middle of its width
        Bitmap picture;
        string pictureOf;
        System.Threading.Tasks.Task<Bitmap> coming; // the picture that another thread makes (Prepare), and of what size
        string comingOf;
        const TextFormatFlags Flags = TextFormatFlags.Left | TextFormatFlags.WordBreak | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix;

        public Hero()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            AccessibleRole = AccessibleRole.StaticText;
        }

        // How much of its height the picture takes, and what tells one picture from another
        int High(int height) { return Math.Min(height, Ui.S((int)(DiscY + 3.6f * DiscRadius))); }
        string Of(int width, int high) { return width + "x" + high + "|" + Ui.Scale + "|" + DiscY + "|" + DiscRadius; }

        // The picture for a panel of that size, made by another thread while the window is made: it is there when the panel is first drawn
        public void Prepare(int width, int height)
        {
            if (Ui.Contrast) return;
            int high = High(height);
            float x = width / 2f, y = Ui.Sf(DiscY), radius = Ui.Sf(DiscRadius);
            comingOf = Of(width, high);
            coming = System.Threading.Tasks.Task.Factory.StartNew(delegate { return Ui.Eclipse(width, high, x, y, radius); });
        }

        // The buttons on it, with the colours of now
        public static void Dress(params PillButton[] buttons)
        {
            foreach (PillButton b in buttons)
            {
                b.BackColor = Ui.Contrast ? Ui.Primary : Ui.HeroText;
                b.ForeColor = Ui.Contrast ? Ui.PrimaryText : Color.FromArgb(11, 11, 13);
            }
        }

        // What it says: the window sets it whole; nothing is drawn again when nothing changed
        public bool Tell(string title, List<HeroLine> lines, int foot)
        {
            var said = new System.Text.StringBuilder(title);
            foreach (HeroLine l in lines) said.Append(". ").Append(l.Text);
            string all = said.ToString();
            if (all == AccessibleName && Foot == foot) return false;
            Title = title;
            Lines = lines;
            Foot = foot;
            AccessibleName = all;
            Invalidate();
            return true;
        }

        int Measure(IDeviceContext g, string text, Font f, int width)
        {
            f = Ui.For(text, f);
            var room = new Size(width, int.MaxValue);
            return g != null ? TextRenderer.MeasureText(g, text, f, room, Flags).Height : TextRenderer.MeasureText(text, f, room, Flags).Height;
        }

        // How tall (pixels) its words are at its width
        public int WordsHeight(IDeviceContext g)
        {
            int inner = Width - Ui.S(40), h = Title.Length > 0 ? Measure(g, Title, Ui.F(25f, "semi"), inner) + Ui.S(10) : 0;
            foreach (HeroLine l in Lines) h += Measure(g, l.Text, Ui.F(16f), inner - Ui.S(l.Sign != null ? 31 : 0)) + Ui.S(8);
            return h;
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing && picture != null) { picture.Dispose(); picture = null; }
            base.Dispose(disposing);
        }

        protected override void OnPaintBackground(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.Clear(Art.Under(this));
            g.SmoothingMode = SmoothingMode.AntiAlias;
            using (GraphicsPath p = Ui.Round(new RectangleF(0, 0, Width - 0.5f, Height - 0.5f), Ui.Sf(28)))
            {
                using (var b = new SolidBrush(Ui.Hero)) g.FillPath(b, p);
                int high = High(Height);
                if (!Ui.Contrast && Width > 0 && high > 0)
                {
                    string of = Of(Width, high);
                    if (picture == null || pictureOf != of)
                    {
                        if (picture != null) picture.Dispose();
                        picture = coming != null && comingOf == of ? coming.Result : Ui.Eclipse(Width, high, Width / 2f, Ui.Sf(DiscY), Ui.Sf(DiscRadius));
                        pictureOf = of;
                        coming = null;
                    }
                    using (var b = new TextureBrush(picture, WrapMode.Clamp))
                    {
                        // (only down to where the picture ends: the panel is black under it)
                        Region before = g.Clip;
                        g.SetClip(new Rectangle(0, 0, Width, high), CombineMode.Intersect);
                        g.FillPath(b, p);
                        g.Clip = before;
                    }
                }
            }
            RectangleF line = new RectangleF(Ui.Sf(0.75f), Ui.Sf(0.75f), Width - 0.5f - Ui.Sf(1.5f), Height - 0.5f - Ui.Sf(1.5f));
            using (GraphicsPath p = Ui.Round(line, Ui.Sf(27)))
            using (var pen = new Pen(Ui.HeroHair, Ui.Sf(1.5f))) g.DrawPath(pen, p);
        }

        protected override void OnPaint(PaintEventArgs e) { using (Mirror.Of(e.Graphics, Width)) DrawOn(e.Graphics); }

        void DrawOn(Graphics g)
        {
            int inner = Width - Ui.S(40), x = Ui.S(20), y = Height - Ui.S(Foot) - WordsHeight(g);
            // (words that reach the light of the eclipse, a long translation: it is dimmed behind them)
            int light = Ui.S((int)(DiscY + DiscRadius * 1.25f));
            if (!Ui.Contrast && y < light)
                using (var b = new LinearGradientBrush(new Rectangle(0, y - Ui.S(60), Width, Ui.S(80)), Color.FromArgb(0, 0, 0, 0), Color.FromArgb(225, 0, 0, 0), 90f))
                using (var d = new SolidBrush(Color.FromArgb(225, 0, 0, 0)))
                {
                    int m = Ui.S(2);
                    g.FillRectangle(b, m, y - Ui.S(59), Width - 2 * m, Ui.S(78));
                    g.FillRectangle(d, m, y + Ui.S(19), Width - 2 * m, Math.Max(0, light + Ui.S(80) - y));
                }
            if (Title.Length > 0)
            {
                int h = Measure(g, Title, Ui.F(25f, "semi"), inner);
                Ui.Draw(g, Title, Ui.F(25f, "semi"), new Rectangle(x, y, inner, h + 1), Ui.HeroText, Flags);
                y += h + Ui.S(10);
            }
            foreach (HeroLine l in Lines)
            {
                int left = l.Sign != null ? Ui.S(31) : 0, h = Measure(g, l.Text, Ui.F(16f), inner - left);
                if (l.Sign != null) Art.Icon(g, l.Sign, x, y + Ui.Sf(1), Ui.Sf(21), Ui.HeroWarm);
                Ui.Draw(g, l.Text, Ui.F(16f), new Rectangle(x + left, y, inner - left, h + 1), l.Warm ? Ui.HeroWarm : Ui.HeroSoft, Flags);
                y += h + Ui.S(8);
            }
        }
    }

    // What is being done to a disk while it is being done: the eclipse, with its point of light going around it as the work goes on, how
    // much is done, the stage, and what is written now. It follows the progress that the operations report (writing is the first part of
    // the bar, reading it back the rest).
    sealed class WorkList : Control
    {
        int permille;
        public string[] Stages = new string[0];     // each stage, as a sentence ...
        public string[] Short = new string[0];      // ... and in one word, for the capsules
        public string Warning = "", Line = "";
        public int[] Cuts = new[] { 50, 600 };      // where in the progress each stage after the first one starts
        public int Foot;                            // (unscaled) what a button at the bottom takes
        public int Stage { get { int n = 0; foreach (int c in Cuts) if (permille >= c) ++n; return n; } }
        Bitmap glow;
        const TextFormatFlags Middle = TextFormatFlags.HorizontalCenter | TextFormatFlags.WordBreak | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix;

        public WorkList()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw | ControlStyles.Selectable, true);
            AccessibleRole = AccessibleRole.ProgressBar;
            TabStop = true; // (nothing else is on that page: a screen reader stands on it, and says how the work goes)
        }

        public int Permille
        {
            get { return permille; }
            set
            {
                if (permille == value) return;
                bool whole = permille / 10 != value / 10;
                int stage = Stage, ten = permille / 100;
                permille = value;
                // (the ring alone, but where the number or the stage change)
                Invalidate(whole ? ClientRectangle : new Rectangle((Width - Ui.S(300)) / 2, 0, Ui.S(300), Ui.S(RingY + 150)));
                if (!whole) return;
                Name1();
                // (the value as it goes, and the stage by its name when it is another one, or a tenth more is done)
                AccessibilityNotifyClients(AccessibleEvents.ValueChange, -1);
                if (Stage == stage && permille / 100 == ten) return;
                ++Told;
                AccessibilityNotifyClients(AccessibleEvents.NameChange, -1);
            }
        }

        // How many times a screen reader was told where the work is, by its name (for the tests)
        public int Told;

        // What is written now, under the name of the stage
        public void Say(string text)
        {
            if (Line == text) return;
            Line = text;
            Invalidate();
        }

        // (unscaled) the centre of the ring: what the page says, about 560 tall, is in the middle of it
        int RingY { get { return 168 + Math.Max(0, (int)(Height / Ui.Scale) - 560 - Foot) / 2; } }

        // What a screen reader is told: the stage and the percentage
        void Name1()
        {
            AccessibleName = (Stages.Length > Stage ? Stages[Stage] : "") + " " + Percent;
        }

        string Percent
        {
            // Translators: the progress, as a percentage: {0} the number ("62%"); with the space, or without it, that the language writes
            get { return L.F("{0}%", (permille / 10).ToString(L.Numbers)); }
        }

        protected override AccessibleObject CreateAccessibilityInstance() { return new Spoken(this); }

        // (a progress bar says its value too)
        sealed class Spoken : ControlAccessibleObject
        {
            readonly WorkList of;
            public Spoken(WorkList of) : base(of) { this.of = of; }
            public override string Value { get { return of.Percent; } }
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing && glow != null) { glow.Dispose(); glow = null; }
            base.Dispose(disposing);
        }

        // The light around the disc: made once for its size
        void Glow(Graphics g, float cx, float cy)
        {
            int n = (int)Ui.Sf(440);
            if (glow == null || glow.Width != n)
            {
                if (glow != null) glow.Dispose();
                glow = new Bitmap(n, n, System.Drawing.Imaging.PixelFormat.Format32bppPArgb);
                using (Graphics at = Graphics.FromImage(glow))
                using (var path = new GraphicsPath())
                {
                    at.SmoothingMode = SmoothingMode.AntiAlias;
                    path.AddEllipse(0, 0, n, n);
                    using (var b = new PathGradientBrush(path))
                    {
                        Color light = Color.FromArgb(205, 214, 238);
                        // (from the edge of the light to the centre)
                        b.InterpolationColors = new ColorBlend
                        {
                            Colors = new[] { Color.FromArgb(0, light), Color.FromArgb(5, light), Color.FromArgb(16, light), Color.FromArgb(40, light), Color.FromArgb(92, light), Color.FromArgb(92, light) },
                            Positions = new[] { 0f, 0.16f, 0.29f, 0.38f, 0.465f, 1f }
                        };
                        at.FillPath(b, path);
                    }
                }
            }
            g.DrawImageUnscaled(glow, (int)(cx - n / 2f), (int)(cy - n / 2f));
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.Clear(Art.Under(this));
            g.SmoothingMode = SmoothingMode.AntiAlias;
            Art.Fill(g, new RectangleF(0, 0, Width - 0.5f, Height - 0.5f), Ui.Sf(28), Ui.Hero, Ui.HeroHair, Ui.Sf(1.5f));
            float cx = Width / 2f, cy = Ui.Sf(RingY), r = Ui.Sf(118);
            var disc = new RectangleF(cx - r, cy - r, 2 * r, 2 * r);
            if (!Ui.Contrast)
            {
                Region before = g.Clip;
                using (GraphicsPath p = Ui.Round(new RectangleF(Ui.Sf(2), Ui.Sf(2), Width - Ui.Sf(4), Height - Ui.Sf(4)), Ui.Sf(27))) g.SetClip(p, CombineMode.Intersect);
                Glow(g, cx, cy);
                g.Clip = before;
            }
            using (var b = new SolidBrush(Ui.Hero)) g.FillEllipse(b, disc);
            using (var pen = new Pen(Ui.Contrast ? Ui.HeroHair : Color.FromArgb(46, 255, 255, 255), Ui.Sf(2.5f))) g.DrawEllipse(pen, disc);
            // from the first light of the mark, around with the clock
            const float first = -41.5f;
            float sweep = 360f * Math.Max(0, Math.Min(1000, permille)) / 1000f;
            if (sweep > 0)
                using (var pen = new Pen(Ui.Contrast ? Ui.Primary : Color.FromArgb(255, 250, 240), Ui.Sf(4)) { StartCap = LineCap.Round, EndCap = LineCap.Round })
                    g.DrawArc(pen, disc, first, sweep);
            if (!Ui.Contrast)
            {
                // (it stays where the light first breaks through where Windows shows less motion)
                double at = (first + (Ui.LessMotion ? 0 : sweep)) * Math.PI / 180;
                float bx = cx + r * (float)Math.Cos(at), by = cy + r * (float)Math.Sin(at), br = Ui.Sf(25);
                using (var path = new GraphicsPath())
                {
                    path.AddEllipse(bx - br, by - br, 2 * br, 2 * br);
                    using (var b = new PathGradientBrush(path))
                    {
                        b.InterpolationColors = new ColorBlend
                        {
                            Colors = new[] { Color.FromArgb(0, Ui.FirstLight), Color.FromArgb(255, 255, 233, 204), Color.White },
                            Positions = new[] { 0f, 0.75f, 1f }
                        };
                        g.FillPath(b, path);
                    }
                }
            }
            const TextFormatFlags centre = TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix;
            Mirror.Text(g, Percent, Ui.F(62f, "light"), Rectangle.Round(disc), Ui.HeroText, centre);

            int now = Stage, y = Ui.S(RingY + 118 + 34), inner = Width - Ui.S(120), x = Ui.S(60);
            string title = now < Stages.Length ? Stages[now] : "";
            Font big = Ui.F(27f, "semi"), text = Ui.F(16.5f);
            int h = TextRenderer.MeasureText(g, title, Ui.For(title, big), new Size(inner, int.MaxValue), Middle).Height;
            Ui.Draw(g, title, big, new Rectangle(x, y, inner, h + 1), Ui.HeroText, Middle);
            y += h + Ui.S(6);
            h = Line.Length == 0 ? Ui.S(24) : TextRenderer.MeasureText(g, Line, Ui.For(Line, text), new Size(inner, int.MaxValue), Middle).Height;
            Ui.Draw(g, Line, text, new Rectangle(x, y, inner, h + 1), Ui.HeroSoft, Middle);
            y += h + Ui.S(16);
            using (Mirror.Of(g, Width)) y += DrawStages(g, now, y) + Ui.S(18);
            Ui.Draw(g, Warning, Ui.F(15f), new Rectangle(x, y, inner, Height - y - Ui.S(16 + Foot)), Ui.HeroFaint, Middle);
        }

        // The stages, as capsules: done, now, and still to come. How tall they are
        int DrawStages(Graphics g, int now, int y)
        {
            const TextFormatFlags centre = TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix;
            Font f = Ui.F(16f), fnow = Ui.F(16f, "medium");
            var wide = new int[Short.Length];
            int all = 0;
            for (int i = 0; i < Short.Length; ++i)
            {
                wide[i] = Ui.OneLine(g, Short[i], i == now ? fnow : f, centre) + Ui.S(30) + (i < now ? Ui.S(24) : 0);
                all += wide[i] + (i > 0 ? Ui.S(8) : 0);
            }
            float px = (Width - all) / 2f, ph = Ui.Sf(36);
            for (int i = 0; i < Short.Length; ++i)
            {
                Art.Fill(g, new RectangleF(px, y, wide[i], ph), ph / 2, i == now ? Ui.Primary == Color.FromArgb(11, 11, 13) ? Ui.HeroText : Ui.Primary : Ui.HeroQuiet,
                         Ui.HeroHair, Ui.Contrast ? 1.5f : 0);
                Color ink = i == now ? (Ui.Contrast ? Ui.PrimaryText : Color.FromArgb(11, 11, 13)) : Ui.HeroSoft;
                float tx = px + Ui.Sf(15);
                if (i < now) { Art.Icon(g, "ok", tx - Ui.Sf(2), y + Ui.Sf(9), Ui.Sf(18), Ui.HeroWarm); tx += Ui.Sf(24); }
                Ui.Draw(g, Short[i], i == now ? fnow : f, new Rectangle((int)tx, y, (int)(px + wide[i] - Ui.Sf(12) - tx), (int)ph), ink,
                        TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);
                px += wide[i] + Ui.Sf(8);
            }
            return (int)ph;
        }
    }

    // One disk, on its card (Art.Disk)
    sealed class DiskCard : Control
    {
        DiskInfo disk;

        public DiskCard()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            AccessibleRole = AccessibleRole.StaticText;
        }

        public DiskInfo Shown
        {
            get { return disk; }
            set
            {
                disk = value;
                AccessibleName = value == null ? "" : L.List(new[] { value.Title, value.Detail, MainForm.SerialLine(value) });
                Invalidate();
            }
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            e.Graphics.Clear(Art.Under(this));
            if (disk != null) Art.Disk(e.Graphics, new RectangleF(0, 0, Width - 0.5f, Height - 0.5f), disk, false, false);
        }
    }

    // What a disk holds, or will hold, piece by piece (DiskMap), under a line that says when. Wide pieces are drawn wide, but none so narrow
    // that its name does not fit while there is room.
    sealed class DiskBar : Control
    {
        public const int High = 66;     // unscaled
        readonly List<DiskShare> pieces;
        const TextFormatFlags Flags = TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.SingleLine |
                                      TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix;

        public DiskBar(string when, List<DiskShare> pieces)
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            this.pieces = pieces;
            Text = when;
            AccessibleRole = AccessibleRole.StaticText;
            AccessibleName = when + ": " + DiskMap.Said(pieces);
        }

        // Where each piece ends, in pixels, over that width
        public static float[] Widths(float[] least, long[] sizes, float room)
        {
            float need = 0;
            double all = 0;
            for (int i = 0; i < least.Length; ++i) { need += least[i]; all += Math.Max(1, sizes[i]); }
            var w = new float[least.Length];
            for (int i = 0; i < w.Length; ++i)
                w[i] = need >= room ? least[i] * room / need : least[i] + (float)((room - need) * (Math.Max(1, sizes[i]) / all));
            return w;
        }

        protected override void OnPaint(PaintEventArgs e) { using (Mirror.Of(e.Graphics, Width)) DrawOn(e.Graphics); }

        void DrawOn(Graphics g)
        {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.Clear(Art.Under(this));
            Ui.Draw(g, Text, Ui.F(14.5f), new Rectangle(0, 0, Width, Ui.S(22)), Ui.Faint, Flags);
            Font f = Ui.F(15f, "medium");
            var least = new float[pieces.Count];
            var sizes = new long[pieces.Count];
            float gap = Ui.Sf(5), x = 0, y = Ui.Sf(25), h = Ui.Sf(38), room = Width - gap * (least.Length - 1) - 0.5f, words = 0;
            for (int i = 0; i < least.Length; ++i)
            {
                words += least[i] = Ui.OneLine(g, pieces[i].Text, f, Flags) + 1;
                sizes[i] = pieces[i].Size;
            }
            // (each piece holds its words; where they need all the room, with less at their sides)
            float side = Math.Max(Ui.Sf(7), Math.Min(Ui.Sf(13), (room - words) / (2 * least.Length)));
            for (int i = 0; i < least.Length; ++i) least[i] += 2 * side;
            float[] wide = Widths(least, sizes, room);
            for (int i = 0; i < wide.Length; ++i)
            {
                bool lit = pieces[i].Lit;
                Art.Fill(g, new RectangleF(x, y, wide[i], h), Ui.Sf(12), lit ? Ui.Primary : Ui.Surface2, Ui.Hair, Ui.Contrast ? 1.5f : 0);
                Ui.Draw(g, pieces[i].Text, f, Rectangle.Round(new RectangleF(x + side, y, wide[i] - 2 * side, h)), lit ? Ui.PrimaryText : Ui.Text, Flags);
                x += wide[i] + gap;
            }
        }
    }

    // One thing that was looked at: its icon, its name and what was found, on as many lines as it takes
    sealed class FactRow : Control
    {
        string text = "";
        public string Sign;
        public bool Warm;       // it can be repaired
        // (TextBoxControl: a path, which has no spaces, goes on in the next line)
        const TextFormatFlags Flags = TextFormatFlags.Left | TextFormatFlags.WordBreak | TextFormatFlags.TextBoxControl | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix;

        public FactRow()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            AccessibleRole = AccessibleRole.StaticText;
        }

        public void Tell(string sign, string name, string found, bool warm)
        {
            Sign = sign;
            Text = name;
            text = found;
            Warm = warm;
            AccessibleName = name + ": " + found;
            Invalidate();
        }

        int Room { get { return Width - Ui.S(42); } }
        int NameHigh(IDeviceContext g) { return Ui.LinesHeight(g, Text, Ui.F(17f, "medium"), Room, Flags); }

        public int Needed()
        {
            return (int)Math.Ceiling((NameHigh(null) + Ui.LinesHeight(null, text, Ui.F(15f), Room, Flags)) / Ui.Scale) + 2;
        }

        protected override void OnPaint(PaintEventArgs e) { using (Mirror.Of(e.Graphics, Width)) DrawOn(e.Graphics); }

        void DrawOn(Graphics g)
        {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.Clear(Art.Under(this));
            Art.Icon(g, Sign, 0, Ui.Sf(2), Ui.Sf(26), Warm ? Ui.WarmText : Ui.Text);
            int h = NameHigh(g);
            Ui.Draw(g, Text, Ui.F(17f, "medium"), new Rectangle(Ui.S(42), 0, Room, h + 1), Ui.Text, Flags);
            Ui.Draw(g, text, Ui.F(15f), new Rectangle(Ui.S(42), h, Room, Height - h), Warm ? Ui.WarmText : Ui.Soft, Flags);
        }
    }

    // The first of the tools, over the whole width: black, with the eclipse at its right (where its words end)
    sealed class Tile : Button
    {
        string detail = "";
        Bitmap picture;
        bool pictureTurned;
        const int Light = 330; // (unscaled) how wide the part with the eclipse is
        const TextFormatFlags Flags = TextFormatFlags.Left | TextFormatFlags.WordBreak | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix;

        public Tile()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            FlatStyle = FlatStyle.Flat;
            FlatAppearance.BorderSize = 0;
            UseMnemonic = false;
        }

        public string Sign;
        public string Detail
        {
            get { return detail; }
            set { if (detail != value) { detail = value; AccessibleDescription = value; Invalidate(); } }
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing && picture != null) { picture.Dispose(); picture = null; }
            base.Dispose(disposing);
        }

        int Room { get { return Width - Ui.S(Ui.Contrast ? 48 : 24 + Light); } }

        // How tall (unscaled) it has to be for its words at its width
        public int Needed(int least)
        {
            return Math.Max(least, (int)Math.Ceiling((Ui.LinesHeight(null, Text, Ui.F(22f, "semi"), Room, Flags) + Ui.LinesHeight(null, detail, Ui.F(16.5f), Room, Flags)) / Ui.Scale) + 42 + 4 + 40);
        }

        protected override void OnPaint(PaintEventArgs e) { using (Mirror.Of(e.Graphics, Width)) DrawOn(e.Graphics); }

        void DrawOn(Graphics g)
        {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.Clear(Art.Under(this));
            Art.Fill(g, new RectangleF(0, 0, Width - 0.5f, Height - 0.5f), Ui.Sf(28), Ui.Hero, Ui.HeroHair, Ui.Sf(1.5f));
            if (!Ui.Contrast)
            {
                int w = Ui.S(Light);
                if (picture == null || picture.Width != w || picture.Height != Height || pictureTurned != Mirror.On)
                {
                    if (picture != null) picture.Dispose();
                    pictureTurned = Mirror.On;
                    picture = Ui.Eclipse(w, Height, Ui.Sf(pictureTurned ? Light - 190 : 190), Height * 0.55f, Ui.Sf(62));
                }
                Region before = g.Clip;
                using (GraphicsPath p = Ui.Round(new RectangleF(Ui.Sf(2), Ui.Sf(2), Width - Ui.Sf(4) - 0.5f, Height - Ui.Sf(4) - 0.5f), Ui.Sf(26))) g.SetClip(p, CombineMode.Intersect);
                GraphicsState turned;
                g.DrawImageUnscaled(picture, (int)Mirror.Still(g, Width - w, w, out turned), 0);
                g.Restore(turned);
                g.Clip = before;
            }
            if (Focused && ShowFocusCues) Art.Focus(g, Width, Height, Ui.Sf(28));
            int name = Ui.LinesHeight(g, Text, Ui.F(22f, "semi"), Room, Flags), more = Ui.LinesHeight(g, detail, Ui.F(16.5f), Room, Flags);
            int y = (Height - Ui.S(42) - name - Ui.S(4) - more) / 2;
            Art.Icon(g, Sign, Ui.Sf(24), y, Ui.Sf(32), Ui.HeroWarm);
            y += Ui.S(42);
            Ui.Draw(g, Text, Ui.F(22f, "semi"), new Rectangle(Ui.S(24), y, Room, name + 1), Ui.HeroText, Flags);
            Ui.Draw(g, detail, Ui.F(16.5f), new Rectangle(Ui.S(24), y + name + Ui.S(4), Room, more + 1), Ui.HeroSoft, Flags);
        }
    }

    // A row that opens something: its name, what is there, and an arrow; Sign: an icon before them
    sealed class RowButton : Button
    {
        string detail = "";
        bool hover;
        public string Sign;
        const TextFormatFlags Flags = TextFormatFlags.Left | TextFormatFlags.NoPadding | TextFormatFlags.EndEllipsis | TextFormatFlags.SingleLine | TextFormatFlags.NoPrefix;
        const TextFormatFlags Lines = TextFormatFlags.Left | TextFormatFlags.NoPadding | TextFormatFlags.WordBreak | TextFormatFlags.NoPrefix;

        public RowButton()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            FlatStyle = FlatStyle.Flat;
            FlatAppearance.BorderSize = 0;
            UseMnemonic = false;
        }

        public string Detail
        {
            get { return detail; }
            set { if (detail != value) { detail = value; AccessibleDescription = value; Invalidate(); } }
        }

        int Room { get { return Width - Ui.S(20 + 52 + (Sign != null ? 46 : 0)); } }

        // How tall (unscaled) a row with an icon has to be for its words at its width
        public int Needed(int least)
        {
            return Math.Max(least, (int)Math.Ceiling((Ui.LinesHeight(null, Text, Ui.F(17f, "medium"), Room, Lines) + (detail.Length == 0 ? 0 : Ui.LinesHeight(null, detail, Ui.F(15f), Room, Lines))) / Ui.Scale) + 24);
        }

        protected override void OnMouseEnter(EventArgs e) { hover = true; Invalidate(); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { hover = false; Invalidate(); base.OnMouseLeave(e); }
        protected override void OnEnabledChanged(EventArgs e) { Invalidate(); base.OnEnabledChanged(e); }

        protected override void OnPaint(PaintEventArgs e) { using (Mirror.Of(e.Graphics, Width)) DrawOn(e.Graphics); }

        void DrawOn(Graphics g)
        {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.Clear(Art.Under(this));
            // (a row that lies on a panel is a little lighter than it)
            Color still = Art.Under(this) == Ui.Surface ? Ui.Surface2 : Ui.Surface, over = still == Ui.Surface ? Ui.Surface2 : Ui.QuietHover;
            Art.Fill(g, new RectangleF(0, 0, Width - 0.5f, Height - 0.5f), Math.Min(Ui.Sf(Sign != null ? 20 : 28), Height / 2f), hover && Enabled ? over : still, Ui.Hair,
                     still == Ui.Surface || Ui.Contrast ? Ui.Sf(1.5f) : 0);
            if (Focused && ShowFocusCues) Art.Focus(g, Width, Height, Math.Min(Ui.Sf(28), Height / 2f));
            int w = Room, mid = Height / 2;
            if (Sign != null)
            {
                // (what it opens is said in full, on as many lines as it takes)
                int x = Ui.S(20 + 46), name = Ui.LinesHeight(g, Text, Ui.F(17f, "medium"), w, Lines), more = Ui.LinesHeight(g, detail, Ui.F(15f), w, Lines);
                int y = (Height - name - more) / 2;
                Art.Icon(g, Sign, Ui.Sf(22), mid - Ui.Sf(14), Ui.Sf(28), Enabled ? Ui.WarmText : Ui.DisabledText);
                Ui.Draw(g, Text, Ui.F(17f, "medium"), new Rectangle(x, y, w, name + 1), Enabled ? Ui.Text : Ui.DisabledText, Lines);
                Ui.Draw(g, detail, Ui.F(15f), new Rectangle(x, y + name, w, more + 1), Enabled ? Ui.Faint : Ui.DisabledText, Lines);
            }
            else if (detail.Length == 0)
            {
                int name = Ui.LinesHeight(g, Text, Ui.F(17f, "medium"), w, Lines);
                Ui.Draw(g, Text, Ui.F(17f, "medium"), new Rectangle(Ui.S(20), (Height - name) / 2, w, name + 1), Enabled ? Ui.Text : Ui.DisabledText, Lines);
            }
            else
            {
                Ui.Draw(g, Text, Ui.F(17f, "medium"), new Rectangle(Ui.S(20), mid - Ui.S(23), w, Ui.S(24)), Enabled ? Ui.Text : Ui.DisabledText, Flags);
                Ui.Draw(g, detail, Ui.F(15f), new Rectangle(Ui.S(20), mid + Ui.S(1), w, Ui.S(21)), Enabled ? Ui.Faint : Ui.DisabledText, Flags);
            }
            Art.Icon(g, "next", Width - Ui.Sf(44), mid - Ui.Sf(11), Ui.Sf(22), Enabled ? Ui.Soft : Ui.DisabledText);
        }
    }

    // A text on a round ground of its own: the notices of the questions
    sealed class Callout : Say
    {
        protected override void OnPaintBackground(PaintEventArgs e)
        {
            e.Graphics.Clear(Art.Under(this));
            e.Graphics.SmoothingMode = SmoothingMode.AntiAlias;
            Art.Fill(e.Graphics, new RectangleF(0, 0, Width - 0.5f, Height - 0.5f), Ui.Sf(18), BackColor, Ui.Hair, Ui.Contrast ? 1.5f : 0);
        }
    }

    // The progress of a download, thin and round.
    sealed class SlimBar : Control
    {
        int value;
        public int Maximum = 1000;

        public SlimBar()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true);
            AccessibleRole = AccessibleRole.ProgressBar;
        }

        public int Value
        {
            get { return value; }
            set { if (this.value != value) { this.value = value; Invalidate(); } }
        }

        protected override void OnPaint(PaintEventArgs e) { using (Mirror.Of(e.Graphics, Width)) DrawOn(e.Graphics); }

        void DrawOn(Graphics g)
        {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.Clear(Art.Under(this));
            var r = new RectangleF(0, Height / 2f - Ui.Sf(4), Width - 1, Ui.Sf(8));
            Art.Fill(g, r, Ui.Sf(4), Ui.Off, Ui.Hair, Ui.Contrast ? 1 : 0);
            float w = r.Width * Math.Max(0, Math.Min(Maximum, value)) / Maximum;
            if (w >= 1) Art.Fill(g, new RectangleF(r.Left, r.Top, Math.Max(w, r.Height), r.Height), Ui.Sf(4), Ui.On, Ui.Hair, 0);
        }
    }

    // What is taller than its room: it scrolls with the wheel and, when the keyboard is on it, with the arrows
    sealed class ScrollBox : Panel
    {
        public ScrollBox()
        {
            SetStyle(ControlStyles.Selectable, true);
            AutoScroll = true;
            TabStop = true;
        }

        protected override void OnHandleCreated(EventArgs e) { base.OnHandleCreated(e); Ui.DarkScroll(this); }
        protected override void OnMouseDown(MouseEventArgs e) { Focus(); base.OnMouseDown(e); }
        protected override bool IsInputKey(Keys k) { return k == Keys.Up || k == Keys.Down || base.IsInputKey(k); }

        protected override void OnKeyDown(KeyEventArgs e)
        {
            int by = e.KeyCode == Keys.Down ? Ui.S(40) : e.KeyCode == Keys.Up ? -Ui.S(40) : e.KeyCode == Keys.PageDown ? Height - Ui.S(40)
                   : e.KeyCode == Keys.PageUp ? Ui.S(40) - Height : e.KeyCode == Keys.End ? 1 << 20 : e.KeyCode == Keys.Home ? -(1 << 20) : 0;
            if (by != 0) { AutoScrollPosition = new Point(0, Math.Max(0, -AutoScrollPosition.Y + by)); e.Handled = true; }
            base.OnKeyDown(e);
        }
    }

    // A question or a message: a window of its own over the one of the program, with a title, what it says and its buttons
    abstract class Sheet : Form
    {
        protected const int Edge = 28; // unscaled, as Wide and Inner
        protected readonly int Wide, Inner;
        protected readonly int HeadFoot;     // (pixels) where what goes under the title starts

        protected Sheet(string title, int wide)
        {
            Wide = wide;
            Inner = wide - 2 * Edge;
            Mirror.Turn(this);
            Text = title; // (the window is called as its title says: a screen reader starts with it)
            BackColor = Ui.Surface;
            ForeColor = Ui.Text;
            Font = Ui.F(16f);
            FormBorderStyle = FormBorderStyle.FixedDialog;
            MaximizeBox = MinimizeBox = false;
            ShowIcon = false;
            StartPosition = FormStartPosition.CenterParent;
            AutoScaleMode = AutoScaleMode.None;
            var head = new Say();
            head.Text = title;
            head.Font = Ui.F(25f, "semi");
            head.ForeColor = Ui.Text;
            head.SetBounds(Ui.S(Edge - 2), Ui.S(22), Ui.S(Inner + 2), 10); // (as the title of a page: ToolPage.Head)
            head.Height = Ui.TextHeight(head) + 1;
            HeadFoot = head.Bottom + Ui.S(12);
            Controls.Add(head);
        }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            Ui.DarkTitleBar(Handle);
        }

        // A text at y (pixels), as tall as it is; one that would make the window taller than the display scrolls instead. rest: what goes
        // under it (pixels). Where it ends.
        protected int Put(Say text, int y, int rest)
        {
            int width = Ui.S(Inner);
            text.Font = Font; // (it takes it from here only once it is in the window)
            text.SetBounds(Ui.S(Edge), y, width, 10);
            int tall = Ui.TextHeight(text) + 1, most = Most() - y - rest;
            if (tall <= most) { text.Height = tall; Controls.Add(text); return y + tall; }
            var box = new ScrollBox();
            box.BackColor = BackColor;
            box.SetBounds(Ui.S(Edge), y, width, Math.Max(Ui.S(120), most));
            box.Controls.Add(text);
            text.Width = width - SystemInformation.VerticalScrollBarWidth - Ui.S(6);
            Mirror.Put(text, 0, 0, text.Width, Ui.TextHeight(text) + 1);
            box.AccessibleName = text.Text;
            Controls.Add(box);
            return box.Bottom;
        }

        // The tallest that the inside of this window can be on this display
        protected static int Most()
        {
            Rectangle room = Screen.FromPoint(Cursor.Position).WorkingArea;
            return Ui.FixedScale ? Ui.S(980) : room.Height - SystemInformation.CaptionHeight - Ui.S(24);
        }

        // Its buttons at y (pixels), the one of the action at the right and each as wide as its words (an action that is longer than its room
        // goes on two lines); other: null where there is one. Where the window ends.
        protected int Buttons(PillButton action, PillButton other, int y, bool danger)
        {
            int high = Ui.S(48), right = Ui.S(Wide - Edge), no = 0;
            action.Font = Ui.F(16.5f, "medium");
            action.BackColor = danger && !Ui.Contrast ? Ui.Danger : Ui.Primary;
            action.ForeColor = danger && !Ui.Contrast ? (Ui.Dark ? Color.FromArgb(40, 6, 4) : Color.White) : Ui.PrimaryText;
            if (other != null)
            {
                other.Font = action.Font;
                other.Outline = true;
                no = Math.Max(Ui.S(110), Ui.ButtonWidth(other));
            }
            int yes = Math.Min(Math.Max(Ui.S(150), Ui.ButtonWidth(action)), Ui.S(Inner) - (no > 0 ? no + Ui.S(10) : 0));
            action.SetBounds(right - yes, y, yes, high);
            if (other != null)
            {
                other.SetBounds(right - yes - Ui.S(10) - no, y, no, high);
                Controls.Add(other);
            }
            Controls.Add(action);
            return y + high + Ui.S(24);
        }
    }

    // Something said, with one button
    sealed class Note : Sheet
    {
        public Note(string title, string text) : base(title, text.Length > 700 ? 760 : 600)
        {
            var say = new Say();
            say.Text = text;
            say.ForeColor = Ui.Soft;
            var ok = new PillButton();
            ok.Text = L.T("OK");
            ok.DialogResult = DialogResult.OK;
            int y = Put(say, HeadFoot, Ui.S(20 + 48 + 24)) + Ui.S(20);
            ClientSize = new Size(Ui.S(Wide), Buttons(ok, null, y, false));
            AcceptButton = CancelButton = ok;
            ActiveControl = ok;
        }

        public static void Show(IWin32Window owner, string title, string text)
        {
            using (var note = new Note(title, text)) note.ShowDialog(owner);
        }
    }

    // A numbered step of the last page: its number, what to do, and how; what else it holds is put under them by the window
    sealed class StepRow : Control
    {
        public int Number;
        public string Title = "", Body = "";
        public bool Last;
        const TextFormatFlags Flags = TextFormatFlags.Left | TextFormatFlags.WordBreak | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix;

        public StepRow()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            AccessibleRole = AccessibleRole.StaticText;
        }

        int Room { get { return Width - Ui.S(52); } }
        static int High(IDeviceContext g, string text, Font f, int width)
        {
            if (text.Length == 0) return 0;
            f = Ui.For(text, f);
            var room = new Size(width, int.MaxValue);
            return g != null ? TextRenderer.MeasureText(g, text, f, room, Flags).Height : TextRenderer.MeasureText(text, f, room, Flags).Height;
        }

        // How tall (pixels) its words are at its width
        public int Tall
        {
            get
            {
                int h = High(null, Title, Ui.F(17f, "medium"), Room);
                return Above(h) + h + 1 + (Body.Length > 0 ? High(null, Body, Ui.F(16f), Room) + Ui.S(2) : 0);
            }
        }

        // (a title of one line is a little lower, so as to be level with its number)
        static int Above(int h) { return h < Ui.S(30) ? Ui.S(1) : 0; }

        protected override void OnPaint(PaintEventArgs e) { using (Mirror.Of(e.Graphics, Width)) DrawOn(e.Graphics); }

        void DrawOn(Graphics g)
        {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.Clear(Art.Under(this));
            var dot = new RectangleF(0, 0, Ui.Sf(36), Ui.Sf(36));
            Art.Fill(g, dot, Ui.Sf(18), Ui.Quiet, Ui.Hair, Ui.Contrast ? 1.5f : 0);
            Mirror.Text(g, Number.ToString(), Ui.F(17f, "medium"), Rectangle.Round(dot), Ui.Text,
                                  TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
            int h = High(g, Title, Ui.F(17f, "medium"), Room), y = Above(h);
            Ui.Draw(g, Title, Ui.F(17f, "medium"), new Rectangle(Ui.S(52), y, Room, h + 1), Ui.Text, Flags);
            if (Body.Length > 0) Ui.Draw(g, Body, Ui.F(16f), new Rectangle(Ui.S(52), y + h + Ui.S(2), Room, High(g, Body, Ui.F(16f), Room) + 1), Ui.Soft, Flags);
            if (!Last) using (var pen = new Pen(Ui.Hair, Ui.Sf(1))) g.DrawLine(pen, 0, Height - Ui.Sf(1), Width, Height - Ui.Sf(1));
        }
    }
}
