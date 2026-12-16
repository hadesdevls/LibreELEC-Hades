// LibreELEC Hades installer for Windows: the look (colours, scale, the mark) and the few controls drawn here.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using Microsoft.Win32;

namespace Hades.Installer
{
    // Everything that is a colour, a size or a font comes from here, so that the window looks the same in
    // light and in dark and at any scale of the display. Sizes are written in pixels of a display at 100 %
    // and go through S(); fonts are in pixels too (never points: a point is already scaled by Windows
    // where the process is aware of the DPI, and a font scaled twice is the usual fault of a window that
    // "supports" high DPI).
    static class Ui
    {
        public static float Scale = 1f;     // the display's DPI / 96 (the tests set it to draw 150 % and 200 %)
#pragma warning disable 649 // (set only by the tests, which the published program does not carry: there it stays false)
        public static bool FixedScale;      // the tests: the scale is theirs, not the display's
#pragma warning restore 649
        public static bool Dark;            // Windows' "app mode" (the tests set it)

        public static int S(int px) { return (int)Math.Round(px * Scale); }
        public static float Sf(float px) { return px * Scale; }

        // the colours of the mode that is on (Apply)
        public static Color Back, Surface, Text, Soft, Faint, Hair, Ink, InkText, InkSoft, Primary, PrimaryText, PrimaryHover,
                            Warm, WarmText, Ok, Warn, Danger, CalloutBack, CalloutBar, Field, Disabled, DisabledText,
                            Pick, PickText, Green, Disc, TextOff;
        public static readonly Color TextOffOnInk = Color.FromArgb(128, 134, 150);

        // The brand, from the script that draws its pictures (packages/mediacenter/kodi/brand/src/make-brand-images.py).
        public static readonly Color Silver = Color.FromArgb(219, 230, 255);
        public static readonly Color FirstLight = Color.FromArgb(255, 222, 179);

        // Windows' choice for the apps (Settings, Personalization, Colors): the value is 0 for dark. Where it is
        // not there, light.
        public static bool WindowsIsDark()
        {
            try
            {
                using (RegistryKey k = Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize"))
                {
                    object v = k == null ? null : k.GetValue("AppsUseLightTheme");
                    return v is int && (int)v == 0;
                }
            }
            catch (Exception) { return false; }
        }

        public static void Apply()
        {
            Disc = Color.FromArgb(5, 5, 8);
            Ink = Color.FromArgb(10, 11, 16);
            InkText = Color.White;
            InkSoft = Color.FromArgb(165, 173, 190);
            Warm = FirstLight;
            Green = Color.FromArgb(22, 132, 74);
            if (!Dark)
            {
                Back = Color.White;
                Surface = Color.FromArgb(244, 245, 248);
                Text = Color.FromArgb(22, 24, 32);
                Soft = Color.FromArgb(92, 98, 112);
                Faint = Color.FromArgb(108, 114, 128);
                TextOff = Color.FromArgb(108, 114, 128);
                Hair = Color.FromArgb(218, 222, 230);
                Primary = Color.FromArgb(16, 18, 26);
                PrimaryText = Color.White;
                PrimaryHover = Color.FromArgb(44, 48, 62);
                WarmText = Color.FromArgb(150, 92, 10);
                Ok = Color.FromArgb(18, 120, 50);
                Warn = Color.FromArgb(160, 100, 0);
                Danger = Color.FromArgb(176, 32, 32);
                CalloutBack = Color.FromArgb(255, 248, 228);
                CalloutBar = Color.FromArgb(232, 170, 80);
                Field = Color.White;
                Disabled = Color.FromArgb(218, 222, 230);
                DisabledText = Color.FromArgb(92, 98, 112);
                Pick = Color.FromArgb(16, 18, 26);
                PickText = Color.White;
            }
            else
            {
                Back = Color.FromArgb(15, 16, 21);
                Surface = Color.FromArgb(24, 26, 34);
                Text = Color.FromArgb(234, 237, 244);
                Soft = Color.FromArgb(152, 160, 176);
                Faint = Color.FromArgb(132, 140, 156);
                TextOff = Color.FromArgb(132, 140, 156);
                Hair = Color.FromArgb(46, 50, 62);
                Primary = Color.FromArgb(226, 233, 248);
                PrimaryText = Color.FromArgb(10, 11, 16);
                PrimaryHover = Color.White;
                WarmText = Color.FromArgb(240, 190, 120);
                Ok = Color.FromArgb(84, 200, 124);
                Warn = Color.FromArgb(236, 176, 64);
                Danger = Color.FromArgb(240, 100, 100);
                CalloutBack = Color.FromArgb(44, 38, 26);
                CalloutBar = Color.FromArgb(232, 170, 80);
                Field = Color.FromArgb(30, 32, 42);
                Disabled = Color.FromArgb(52, 56, 68);
                DisabledText = Color.FromArgb(150, 158, 174);
                Pick = Color.FromArgb(226, 233, 248);
                PickText = Color.FromArgb(10, 11, 16);
            }
        }

        static readonly Dictionary<string, Font> fonts = new Dictionary<string, Font>();

        // size: in pixels at 100 %. "" is Segoe UI; "semi" its semibold; "light" its light.
        public static Font F(float size, string kind = "")
        {
            string key = kind + "|" + Math.Round(size * Scale, 2).ToString(System.Globalization.CultureInfo.InvariantCulture);
            Font f;
            if (fonts.TryGetValue(key, out f)) return f;
            string name = kind == "semi" ? "Segoe UI Semibold" : kind == "light" ? "Segoe UI Light" : "Segoe UI";
            f = new Font(name, size * Scale, FontStyle.Regular, GraphicsUnit.Pixel);
            fonts[key] = f;
            return f;
        }

        // Where the tests of the window (--capture) gather the texts that do not fit where they are drawn; null otherwise.
        // A text that does not fit in some language is one that its translation made too long (or a font of that
        // language too tall): the tests compare each language with English, where every text fits or is meant not to.
        public static List<string> Overflows = null;

        // A text drawn in a rectangle (TextRenderer.DrawText), and, for the tests, whether it fits there
        public static void Draw(IDeviceContext g, string text, Font font, Rectangle r, Color color, TextFormatFlags flags)
        {
            TextRenderer.DrawText(g, text, font, r, color, flags);
            if (Overflows != null) Fit(g, text, font, r.Size, flags, "drawn at " + r.X + "," + r.Y);
        }

        public static void Fit(IDeviceContext g, string text, Font font, Size room, TextFormatFlags flags, string where)
        {
            if (string.IsNullOrEmpty(text) || room.Width <= 0 || room.Height <= 0) return;
            bool wrap = (flags & TextFormatFlags.WordBreak) != 0;
            Size s = Measure(g, text, font, wrap ? room.Width : int.MaxValue, flags);
            if (s.Width > room.Width || s.Height > room.Height)
                Overflows.Add(where + " in " + room.Width + "x" + room.Height + " (" + font.Name + " " + font.Size + "): needs " +
                              s.Width + "x" + s.Height + ": " + text.Replace("\r\n", " / "));
        }

        // What a text takes drawn with these flags in that width (int.MaxValue: on one line), as Fit measures it: without what
        // would cut it (an ellipsis). g: where it is drawn; null: the display.
        static Size Measure(IDeviceContext g, string text, Font font, int width, TextFormatFlags flags)
        {
            flags &= ~(TextFormatFlags.EndEllipsis | TextFormatFlags.PathEllipsis | TextFormatFlags.WordEllipsis | TextFormatFlags.ModifyString);
            var room = new Size(width, int.MaxValue);
            return g != null ? TextRenderer.MeasureText(g, text, font, room, flags) : TextRenderer.MeasureText(text, font, room, flags);
        }

        // The width of a text on one line, drawn with these flags
        public static int OneLine(IDeviceContext g, string text, Font font, TextFormatFlags flags)
        {
            return string.IsNullOrEmpty(text) ? 0 : Measure(g, text, font, int.MaxValue, flags & ~TextFormatFlags.WordBreak).Width;
        }

        // A text that is meant to be on one line (a button, an option, a heading), when a translation does not fit there: it is
        // broken first where it has two spaces, the place where such a text is meant to break ("Update LibreELEC Hades  (keeps
        // your settings)"), and then where Windows breaks lines.
        public static string Folded(string text)
        {
            int at = text.IndexOf("  ", StringComparison.Ordinal);
            return at < 0 ? text : text.Substring(0, at) + "\r\n" + text.Substring(at + 2).TrimStart(' ');
        }

        // Whether a text meant for one line in r (drawn with flags) is drawn on more lines instead: it does not fit on one, and
        // its box is tall enough for it on more (Folded). shown, at and lines are then what is drawn: centred in the box as the
        // one line was, or at its top.
        public static bool Folds(IDeviceContext g, string text, Font font, Rectangle r, TextFormatFlags flags,
                                 out string shown, out Rectangle at, out TextFormatFlags lines)
        {
            shown = text;
            at = r;
            lines = flags;
            if (string.IsNullOrEmpty(text) || r.Width <= 0 || OneLine(g, text, font, flags) <= r.Width) return false;
            TextFormatFlags many = (flags & ~(TextFormatFlags.VerticalCenter | TextFormatFlags.Bottom | TextFormatFlags.SingleLine)) |
                                   TextFormatFlags.WordBreak;
            string folded = Folded(text);
            int h = Measure(g, folded, font, r.Width, many).Height;
            if (h > r.Height) return false;
            shown = folded;
            lines = many;
            at = new Rectangle(r.X, (flags & TextFormatFlags.VerticalCenter) != 0 ? r.Y + (r.Height - h) / 2 : r.Y, r.Width, h);
            return true;
        }

        // A text meant for one line, as Draw; where a translation does not fit on that line, on more lines if its box has the
        // height for them (Folds). Where the text fits, exactly what Draw does.
        public static void DrawFolded(IDeviceContext g, string text, Font font, Rectangle r, Color color, TextFormatFlags flags)
        {
            string shown;
            Rectangle at;
            TextFormatFlags lines;
            if (Folds(g, text, font, r, flags, out shown, out at, out lines)) Draw(g, shown, font, at, color, lines);
            else Draw(g, text, font, r, color, flags);
        }

        // The height that a text meant for one line takes at that width: its line where it fits, its lines (Folded) where not
        public static int LinesHeight(IDeviceContext g, string text, Font font, int width, TextFormatFlags flags)
        {
            if (string.IsNullOrEmpty(text)) return 0;
            if (OneLine(g, text, font, flags) <= width) return Measure(g, text, font, int.MaxValue, flags & ~TextFormatFlags.WordBreak).Height;
            return Measure(g, Folded(text), font, width, (flags & ~(TextFormatFlags.VerticalCenter | TextFormatFlags.Bottom |
                                                                      TextFormatFlags.SingleLine)) | TextFormatFlags.WordBreak).Height;
        }

        // How wide (pixels) a PillButton has to be for its text on one line
        public static int ButtonWidth(PillButton b)
        {
            return OneLine(null, b.Text, b.Font, PillButton.TextFlags) + S(20);
        }

        // How wide (pixels) a radio button or a check box (Toggle) has to be for its text on one line, and how tall (unscaled) one
        // set at h has to be for its text at its width: h where it fits on one line, the height of its lines where not
        public static int ToggleWidth(Control c)
        {
            return Toggle.TextLeft + OneLine(null, c.Text, c.Font, Toggle.TextFlags);
        }

        public static int ToggleHeight(Control c, int h)
        {
            int room = c.Width - Toggle.TextLeft;
            if (string.IsNullOrEmpty(c.Text) || room <= 0 || OneLine(null, c.Text, c.Font, Toggle.TextFlags) <= room) return h;
            return Math.Max(h, (int)Math.Ceiling(LinesHeight(null, c.Text, c.Font, room, Toggle.TextFlags) / Scale));
        }

        // How wide (pixels) a label has to be for its text on one line, as Windows draws it in a label
        public static int LabelWidth(Label label)
        {
            if (string.IsNullOrEmpty(label.Text)) return 0;
            TextFormatFlags flags = TextFormatFlags.WordBreak | TextFormatFlags.TextBoxControl |
                                    (label.UseMnemonic ? TextFormatFlags.Default : TextFormatFlags.NoPrefix);
            return Measure(null, label.Text, label.Font, int.MaxValue, flags).Width + label.Padding.Horizontal;
        }

        // A width (pixels) set at now, made as wide as need where that is wider, but not past most; never narrower than now
        public static int Wider(int now, int need, int most)
        {
            return need <= now ? now : Math.Max(now, Math.Min(need, most));
        }

        // The height that a label needs for its text, wrapped at its width as Windows wraps it in a label, with its padding
        public static int TextHeight(Label label)
        {
            TextFormatFlags flags = TextFormatFlags.WordBreak | TextFormatFlags.TextBoxControl |
                                    (label.UseMnemonic ? TextFormatFlags.Default : TextFormatFlags.NoPrefix);
            return TextRenderer.MeasureText(label.Text, label.Font, new Size(label.ClientSize.Width - label.Padding.Horizontal, int.MaxValue),
                                            flags).Height + label.Padding.Vertical;
        }

        // The height (unscaled) of a label set at h that grows with a longer text, a translation, up to most
        public static int Grown(Label label, int h, int most)
        {
            if (string.IsNullOrEmpty(label.Text)) return h;
            return Math.Max(h, Math.Min(most, (int)Math.Ceiling(TextHeight(label) / Scale)));
        }

        public static Color Blend(Color a, Color b, float t)
        {
            return Color.FromArgb((int)(a.R + (b.R - a.R) * t), (int)(a.G + (b.G - a.G) * t), (int)(a.B + (b.B - a.B) * t));
        }

        public static GraphicsPath Round(RectangleF r, float radius)
        {
            var p = new GraphicsPath();
            float d = Math.Min(radius * 2, Math.Min(r.Width, r.Height));
            if (d <= 0.5f) { p.AddRectangle(r); return p; }
            p.AddArc(r.Left, r.Top, d, d, 180, 90);
            p.AddArc(r.Right - d, r.Top, d, d, 270, 90);
            p.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90);
            p.AddArc(r.Left, r.Bottom - d, d, d, 90, 90);
            p.CloseFigure();
            return p;
        }

        // A line with the letters spaced apart (tracking: a part of the size of the font).
        public static float DrawTracked(Graphics g, string text, Font f, Color c, float x, float y, float tracking)
        {
            using (var b = new SolidBrush(c))
            using (var fmt = new StringFormat(StringFormat.GenericTypographic))
            {
                fmt.FormatFlags |= StringFormatFlags.MeasureTrailingSpaces;
                g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
                foreach (char ch in text)
                {
                    string s = ch.ToString();
                    g.DrawString(s, f, b, x, y, fmt);
                    float w = ch == ' ' ? f.Size * 0.28f : g.MeasureString(s, f, 1000, fmt).Width;
                    x += w + tracking * f.Size;
                }
            }
            return x;
        }

        // The mark: a dark disc, the thin ring of light around it, thick where the light breaks through and a hair on
        // the far side, that point, and the glow. The same drawing as the pictures of the build, in vector form (the
        // script of the brand computes it per pixel; this is its outline). disc: the colour of the disc, which is the
        // colour of what is behind the mark.
        public static void DrawMark(Graphics g, float cx, float cy, float r, Color disc, bool glow, bool streak)
        {
            SmoothingMode before = g.SmoothingMode;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            const double first = -0.72; // radians: upper right
            float ux = (float)Math.Cos(first), uy = (float)Math.Sin(first);
            if (glow)
            {
                using (var path = new GraphicsPath())
                {
                    float gr = r * 3.0f;
                    path.AddEllipse(cx - gr, cy - gr, 2 * gr, 2 * gr);
                    using (var pg = new PathGradientBrush(path))
                    {
                        pg.CenterPoint = new PointF(cx + ux * r * 0.8f, cy + uy * r * 0.8f);
                        pg.CenterColor = Color.FromArgb(Dark ? 70 : 64, Silver);
                        pg.SurroundColors = new[] { Color.FromArgb(0, Silver) };
                        pg.SetBlendTriangularShape(0.5f, 1f);
                        g.FillPath(pg, path);
                    }
                }
            }
            using (var lg = new LinearGradientBrush(new PointF(cx + ux * r, cy + uy * r), new PointF(cx - ux * r, cy - uy * r),
                                                    Color.FromArgb(255, 253, 247), Color.FromArgb(104, 112, 132)))
                g.FillEllipse(lg, cx - r, cy - r, 2 * r, 2 * r);
            float r0 = 0.94f * r, off = 0.05f * r;
            using (var b = new SolidBrush(disc))
                g.FillEllipse(b, cx - ux * off - r0, cy - uy * off - r0, 2 * r0, 2 * r0);
            float px = cx + ux * r * 0.97f, py = cy + uy * r * 0.97f;
            using (var path = new GraphicsPath())
            {
                float hr = Math.Max(r * 0.42f, 3f);
                path.AddEllipse(px - hr, py - hr, 2 * hr, 2 * hr);
                using (var pg = new PathGradientBrush(path))
                {
                    pg.CenterColor = Color.FromArgb(235, FirstLight);
                    pg.SurroundColors = new[] { Color.FromArgb(0, FirstLight) };
                    g.FillPath(pg, path);
                }
            }
            float bead = Math.Max(r * 0.075f, 1.1f);
            using (var b = new SolidBrush(Color.FromArgb(255, 252, 240)))
                g.FillEllipse(b, px - bead, py - bead, 2 * bead, 2 * bead);
            if (streak)
            {
                float len = r * 1.9f;
                using (var lg = new LinearGradientBrush(new PointF(px, py), new PointF(px + len, py), Color.FromArgb(120, 255, 244, 224), Color.FromArgb(0, 255, 244, 224)))
                using (var pen = new Pen(lg, Math.Max(1f, r * 0.018f)))
                    g.DrawLine(pen, px, py, px + len, py);
            }
            g.SmoothingMode = before;
        }

        [DllImport("user32.dll")] static extern uint GetDpiForSystem();
        [DllImport("user32.dll")] static extern uint GetDpiForWindow(IntPtr hwnd);
        [DllImport("user32.dll")] static extern int GetSystemMetricsForDpi(int index, uint dpi);

        // The DPI of the display (Windows 10 1607 and later; elsewhere 96, and Windows scales the window itself).
        public static float SystemScale()
        {
            try { return GetDpiForSystem() / 96f; } catch (Exception) { return 1f; }
        }

        public static float WindowScale(IntPtr hwnd)
        {
            try { uint d = GetDpiForWindow(hwnd); return d == 0 ? SystemScale() : d / 96f; } catch (Exception) { return SystemScale(); }
        }

        static System.IO.Stream IconStream()
        {
            return System.Reflection.Assembly.GetExecutingAssembly().GetManifestResourceStream("Hades.Installer.app.ico");
        }

        // The icon of the window from the one of the program (embedded a second time as a resource, for it holds all its sizes):
        // the one of the title bar and the one of the taskbar and Alt+Tab, each at the size that the display wants.
        public static Icon AppIcon(bool small)
        {
            try
            {
                using (System.IO.Stream st = IconStream())
                {
                    if (st == null) return null;
                    uint dpi = (uint)Math.Round(Scale * 96);
                    int n = 0;
                    try { n = GetSystemMetricsForDpi(small ? 49 : 11, dpi); } catch (Exception) { }
                    if (n <= 0) n = (int)Math.Round((small ? 16 : 32) * Scale);
                    return new Icon(st, new Size(n, n));
                }
            }
            catch (Exception) { return null; }
        }

        [DllImport("uxtheme.dll", CharSet = CharSet.Unicode)]
        static extern int SetWindowTheme(IntPtr hwnd, string subApp, string subIdList);

        // The drop-down list and the spin box in the dark mode: the parts of Windows that draw them have a dark theme
        // (Windows 10 1809 and later; elsewhere the call fails and they stay as they are).
        public static void DarkControl(Control c)
        {
            if (!Dark || !c.IsHandleCreated) return;
            try { SetWindowTheme(c.Handle, "DarkMode_CFD", null); } catch (Exception) { }
        }

        // The title bar of the dark mode (Windows 10 1903 and later; elsewhere the call is refused and nothing happens).
        [DllImport("dwmapi.dll")]
        static extern int DwmSetWindowAttribute(IntPtr hwnd, int attribute, ref int value, int size);

        public static void DarkTitleBar(IntPtr handle)
        {
            try
            {
                int on = Dark ? 1 : 0;
                if (DwmSetWindowAttribute(handle, 20, ref on, 4) != 0) DwmSetWindowAttribute(handle, 19, ref on, 4);
            }
            catch (Exception) { }
        }

        // The colours of a menu (the list of the languages), from those of the mode that is on
        public sealed class MenuColors : ProfessionalColorTable
        {
            public override Color ToolStripDropDownBackground { get { return Surface; } }
            public override Color MenuBorder { get { return Hair; } }
            public override Color MenuItemBorder { get { return Hair; } }
            public override Color MenuItemSelected { get { return Blend(Surface, Text, 0.10f); } }
            public override Color CheckBackground { get { return Surface; } }
            public override Color CheckSelectedBackground { get { return Blend(Surface, Text, 0.10f); } }
            public override Color CheckPressedBackground { get { return Blend(Surface, Text, 0.10f); } }
            public override Color ImageMarginGradientBegin { get { return Surface; } }
            public override Color ImageMarginGradientMiddle { get { return Surface; } }
            public override Color ImageMarginGradientEnd { get { return Surface; } }
        }
    }

    // A numbered heading of a step: a circle with its number (or a tick, once the step is done) and its name.
    sealed class StepHead : Control
    {
        public int Number;
        public int State; // 0 not yet, 1 now, 2 done
        public bool Numbered = true;

        public StepHead()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer |
                     ControlStyles.ResizeRedraw | ControlStyles.SupportsTransparentBackColor, true);
            BackColor = Color.Transparent;
        }

        public void SetState(int state)
        {
            if (state == State) return;
            State = state;
            Invalidate();
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            float d = Ui.Sf(24);
            float x = 0;
            if (Numbered)
            {
                var box = new RectangleF(1, (Height - d) / 2f, d - 2, d - 2);
                if (State == 2)
                {
                    using (var b = new SolidBrush(Ui.Ok)) g.FillEllipse(b, box);
                    using (var pen = new Pen(Color.White, Math.Max(1.6f, Ui.Sf(2f))))
                    {
                        pen.StartCap = pen.EndCap = LineCap.Round;
                        pen.LineJoin = LineJoin.Round;
                        g.DrawLines(pen, new[] { new PointF(box.Left + box.Width * 0.27f, box.Top + box.Height * 0.53f),
                                                 new PointF(box.Left + box.Width * 0.44f, box.Top + box.Height * 0.69f),
                                                 new PointF(box.Left + box.Width * 0.73f, box.Top + box.Height * 0.33f) });
                    }
                }
                else
                {
                    if (State == 1) using (var b = new SolidBrush(Ui.Primary)) g.FillEllipse(b, box);
                    else using (var pen = new Pen(Ui.Faint, Math.Max(1f, Ui.Sf(1.4f)))) g.DrawEllipse(pen, box);
                    TextRenderer.DrawText(g, Number.ToString(), Ui.F(12.5f, "semi"), Rectangle.Round(box),
                                          State == 1 ? Ui.PrimaryText : Ui.Soft,
                                          TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
                }
                x = d + Ui.Sf(10);
            }
            Ui.Draw(g, Text, Ui.F(15f, "semi"), new Rectangle((int)x, 0, Width - (int)x, Height), Ui.Text,
                                  TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding | TextFormatFlags.EndEllipsis);
        }
    }

    // The big buttons: the colour is the BackColor that the window sets, the text the ForeColor; off, it is grey.
    sealed class PillButton : Button
    {
        bool hover, down;
        public bool Outline;    // a quiet button: its colour is the surface, with a hairline
        public const TextFormatFlags TextFlags = TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis |
                                                 TextFormatFlags.NoPadding;

        public PillButton()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true);
            FlatStyle = FlatStyle.Flat;
            FlatAppearance.BorderSize = 0;
        }

        protected override void OnMouseEnter(EventArgs e) { hover = true; Invalidate(); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { hover = down = false; Invalidate(); base.OnMouseLeave(e); }
        protected override void OnMouseDown(MouseEventArgs e) { down = true; Invalidate(); base.OnMouseDown(e); }
        protected override void OnMouseUp(MouseEventArgs e) { down = false; Invalidate(); base.OnMouseUp(e); }
        protected override void OnEnabledChanged(EventArgs e) { Invalidate(); base.OnEnabledChanged(e); }

        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.Clear(Parent != null ? Parent.BackColor : Ui.Back);
            Color fill = Outline ? Ui.Surface : Enabled ? BackColor : Ui.Disabled;
            if (Enabled && hover) fill = Mix(fill, Ui.Dark ? Color.White : Color.FromArgb(70, 76, 96), 0.18f);
            if (Enabled && down) fill = Mix(fill, Color.Black, 0.18f);
            var r = new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f);
            using (GraphicsPath p = Ui.Round(r, Ui.Sf(8)))
            using (var b = new SolidBrush(fill))
            {
                g.FillPath(b, p);
                if (Outline) using (var pen = new Pen(Ui.Hair)) g.DrawPath(pen, p);
            }
            // (on one line; a translation that does not fit there goes on two where the button is tall enough: Ui.Folds)
            Ui.DrawFolded(g, Text, Font, new Rectangle(Ui.S(10), 0, Width - Ui.S(20), Height), Enabled ? ForeColor : Ui.DisabledText, TextFlags);
            if (Focused && ShowFocusCues)
                using (GraphicsPath p = Ui.Round(new RectangleF(Ui.Sf(3), Ui.Sf(3), Width - Ui.Sf(7), Height - Ui.Sf(7)), Ui.Sf(6)))
                using (var pen = new Pen(Color.FromArgb(150, ForeColor)) { DashStyle = DashStyle.Dot })
                    g.DrawPath(pen, p);
        }

        static Color Mix(Color a, Color b, float t)
        {
            return Color.FromArgb((int)(a.R + (b.R - a.R) * t), (int)(a.G + (b.G - a.G) * t), (int)(a.B + (b.B - a.B) * t));
        }
    }

    // A text on a tinted ground with a bar at its left: the notices and the explanations.
    sealed class Callout : Label
    {
        public Color Bar = Ui.CalloutBar;

        protected override void OnPaint(PaintEventArgs e)
        {
            base.OnPaint(e);
            using (var b = new SolidBrush(Bar))
                e.Graphics.FillRectangle(b, 0, 0, Math.Max(3, Ui.S(4)), Height);
        }
    }

    // The progress, thin and round.
    sealed class SlimBar : Control
    {
        int value;
        public int Maximum = 1000;

        public SlimBar() { SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true); }

        public int Value
        {
            get { return value; }
            set { if (this.value != value) { this.value = value; Invalidate(); } }
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.Clear(Parent != null ? Parent.BackColor : Ui.Back);
            var r = new RectangleF(0, Height / 2f - Ui.Sf(4), Width - 1, Ui.Sf(8));
            using (GraphicsPath p = Ui.Round(r, Ui.Sf(4)))
            using (var b = new SolidBrush(Ui.Hair))
                g.FillPath(b, p);
            float w = r.Width * Math.Max(0, Math.Min(Maximum, value)) / Maximum;
            if (w >= 1)
                using (GraphicsPath p = Ui.Round(new RectangleF(r.Left, r.Top, w, r.Height), Ui.Sf(4)))
                using (var b = new LinearGradientBrush(new RectangleF(r.Left, r.Top, Math.Max(w, 2), r.Height), Ui.Primary,
                                                       Ui.Dark ? Ui.FirstLight : Color.FromArgb(150, 92, 10), LinearGradientMode.Horizontal))
                    g.FillPath(b, p);
        }
    }

    // Short words in rounded boxes, wrapped over the width: the keys of the boot menu.
    sealed class Chips : Control
    {
        public string[] Items = new string[0];

        public Chips()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true);
        }

        // where each chip goes, and the height that they take
        public int Flow(Graphics g, List<Rectangle> into)
        {
            Font f = Ui.F(12.5f, "semi");
            int x = 0, y = 0, h = Ui.S(28), gap = Ui.S(8);
            foreach (string s in Items)
            {
                int w = TextRenderer.MeasureText(g, s, f, new Size(1000, 100), TextFormatFlags.NoPadding).Width + Ui.S(22);
                if (x > 0 && x + w > Width) { x = 0; y += h + gap; }
                if (into != null) into.Add(new Rectangle(x, y, w, h));
                x += w + gap;
            }
            return y + h;
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.Clear(Parent != null ? Parent.BackColor : Ui.Back);
            var at = new List<Rectangle>();
            Flow(g, at);
            for (int i = 0; i < at.Count; ++i)
            {
                Rectangle r = at[i];
                using (GraphicsPath p = Ui.Round(new RectangleF(r.Left + 0.5f, r.Top + 0.5f, r.Width - 1, r.Height - 1), r.Height / 2f))
                {
                    using (var b = new SolidBrush(Ui.Surface)) g.FillPath(b, p);
                    using (var pen = new Pen(Ui.Hair)) g.DrawPath(pen, p);
                }
                TextRenderer.DrawText(g, Items[i], Ui.F(12.5f, "semi"), r, Ui.Text,
                                      TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
            }
        }
    }

    // One step of "how to start it": its number, what to do, and a line more.
    sealed class StepCard : Control
    {
        public int Number;
        public string Title = "", Body = "";

        const TextFormatFlags TitleFlags = TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis |
                                           TextFormatFlags.NoPadding;
        const TextFormatFlags BodyFlags = TextFormatFlags.WordBreak | TextFormatFlags.NoPadding;

        public StepCard()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true);
        }

        // How much taller (pixels) than the line next to the number the title is: nothing where it fits on that line; where a
        // translation does not, the height of its other lines (it is centred on the number, and the text under it goes down)
        int TitleMore(IDeviceContext g)
        {
            return Math.Max(0, Ui.LinesHeight(g, Title, Ui.F(13.5f, "semi"), Width - Ui.S(54), TitleFlags) - Ui.S(28));
        }

        // How tall (unscaled) the card has to be, at its width, for its title and its text: at least h
        public int Needed(int h)
        {
            int more = TitleMore(null);
            int body = string.IsNullOrEmpty(Body) ? 0
                     : TextRenderer.MeasureText(Body, Ui.F(12.5f), new Size(Width - Ui.S(28), int.MaxValue), BodyFlags).Height;
            return Math.Max(h, (int)Math.Ceiling((Ui.S(58) + more - more / 2 + body) / Ui.Scale));
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.Clear(Parent != null ? Parent.BackColor : Ui.Back);
            using (GraphicsPath p = Ui.Round(new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f), Ui.Sf(10)))
            {
                using (var b = new SolidBrush(Ui.Surface)) g.FillPath(b, p);
                using (var pen = new Pen(Ui.Hair)) g.DrawPath(pen, p);
            }
            var box = new RectangleF(Ui.Sf(14), Ui.Sf(14), Ui.Sf(28), Ui.Sf(28));
            using (var b = new SolidBrush(Ui.Primary)) g.FillEllipse(b, box);
            TextRenderer.DrawText(g, Number.ToString(), Ui.F(14f, "semi"), Rectangle.Round(box), Ui.PrimaryText,
                                  TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
            int more = TitleMore(g), up = more / 2;
            Ui.DrawFolded(g, Title, Ui.F(13.5f, "semi"), new Rectangle(Ui.S(50), Ui.S(14) - up, Width - Ui.S(54), Ui.S(28) + more), Ui.Text,
                          TitleFlags);
            Ui.Draw(g, Body, Ui.F(12.5f), new Rectangle(Ui.S(14), Ui.S(52) + more - up, Width - Ui.S(28), Height - Ui.S(58) - (more - up)),
                    Ui.Soft, BodyFlags);
        }
    }

    // What is being done to the disk while it is being done: the three stages, the one that runs now, and the warning.
    // It follows the progress that the operations report (writing is the first part of the bar, reading it back the rest).
    sealed class WorkList : Control
    {
        public int Permille;
        public string[] Stages = new string[0];
        public string Warning = "";

        public WorkList()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true);
        }

        public int[] Cuts = new[] { 50, 600 };   // where in the progress each stage after the first one starts
        public int Stage { get { int n = 0; foreach (int c in Cuts) if (Permille >= c) ++n; return n; } }

        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.Clear(Parent != null ? Parent.BackColor : Ui.Back);
            int row = Ui.S(40), now = Stage;
            for (int i = 0; i < Stages.Length; ++i)
            {
                float cy = Ui.Sf(20) + i * row, d = Ui.Sf(24);
                var box = new RectangleF(Ui.Sf(8), cy - d / 2f, d, d);
                bool done = i < now || Permille >= 1000;
                if (done)
                {
                    using (var b = new SolidBrush(Ui.Ok)) g.FillEllipse(b, box);
                    using (var pen = new Pen(Color.White, Math.Max(1.6f, Ui.Sf(2f))) { StartCap = LineCap.Round, EndCap = LineCap.Round, LineJoin = LineJoin.Round })
                        g.DrawLines(pen, new[] { new PointF(box.Left + d * 0.27f, box.Top + d * 0.53f), new PointF(box.Left + d * 0.44f, box.Top + d * 0.69f),
                                                 new PointF(box.Left + d * 0.73f, box.Top + d * 0.33f) });
                }
                else if (i == now)
                {
                    using (var b = new SolidBrush(Ui.Primary)) g.FillEllipse(b, box);
                    using (var b = new SolidBrush(Ui.FirstLight)) g.FillEllipse(b, box.Left + d * 0.36f, box.Top + d * 0.36f, d * 0.28f, d * 0.28f);
                }
                else using (var pen = new Pen(Ui.Faint, Math.Max(1f, Ui.Sf(1.4f)))) g.DrawEllipse(pen, box);
                Ui.Draw(g, Stages[i], Ui.F(14f, i == now && !done ? "semi" : ""), new Rectangle(Ui.S(48), (int)(cy - Ui.Sf(12)), Width - Ui.S(56), Ui.S(24)),
                                      done || i == now ? Ui.Text : Ui.Faint,
                                      TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding | TextFormatFlags.EndEllipsis);
            }
            Ui.Draw(g, Warning, Ui.F(13f, "semi"), new Rectangle(Ui.S(8), Stages.Length * row + Ui.S(10), Width - Ui.S(16), Ui.S(24)), Ui.Warn,
                                  TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding | TextFormatFlags.EndEllipsis);
        }
    }

    // Radio buttons and check boxes drawn here, so that the disabled ones keep a colour that can be read in both modes
    // (Windows draws them in its grey, which nearly disappears on a dark ground).
    static class Toggle
    {
        public const TextFormatFlags TextFlags = TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding |
                                                 TextFormatFlags.EndEllipsis;
        // where the text starts (pixels): after the box and a gap
        public static int TextLeft { get { return (int)(Ui.Sf(16) + Ui.Sf(9)); } }

        public static void Paint(Graphics g, Control c, bool radio, bool isChecked)
        {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.Clear(c.Parent != null ? c.Parent.BackColor : Ui.Back);
            bool on = c.Enabled;
            Color edge = on ? Ui.Soft : Ui.TextOff;
            float d = Ui.Sf(16), x = Ui.Sf(1), y = (c.Height - d) / 2f;
            var box = new RectangleF(x, y, d, d);
            using (var pen = new Pen(edge, Math.Max(1.2f, Ui.Sf(1.5f))))
            using (var fill = new SolidBrush(isChecked && !radio ? (on ? Ui.Primary : Ui.TextOff) : Ui.Back))
            {
                if (radio) { g.FillEllipse(fill, box); g.DrawEllipse(pen, box); }
                else
                {
                    using (GraphicsPath p = Ui.Round(box, Ui.Sf(3))) { g.FillPath(fill, p); g.DrawPath(pen, p); }
                }
            }
            if (isChecked)
            {
                if (radio)
                    using (var b = new SolidBrush(on ? Ui.Primary : Ui.TextOff))
                        g.FillEllipse(b, x + d * 0.27f, y + d * 0.27f, d * 0.46f, d * 0.46f);
                else
                    using (var pen = new Pen(Ui.PrimaryText, Math.Max(1.5f, Ui.Sf(2f))) { StartCap = LineCap.Round, EndCap = LineCap.Round, LineJoin = LineJoin.Round })
                        g.DrawLines(pen, new[] { new PointF(x + d * 0.24f, y + d * 0.52f), new PointF(x + d * 0.43f, y + d * 0.71f), new PointF(x + d * 0.77f, y + d * 0.30f) });
            }
            var text = new Rectangle(TextLeft, 0, c.Width - TextLeft, c.Height);
            // (on one line; a translation that does not fit there goes on more where the window made the control tall enough:
            // Ui.ToggleHeight)
            string shown;
            Rectangle at;
            TextFormatFlags lines;
            bool folded = Ui.Folds(g, c.Text, c.Font, text, TextFlags, out shown, out at, out lines);
            if (folded) Ui.Draw(g, shown, c.Font, at, on ? Ui.Text : Ui.TextOff, lines);
            else Ui.Draw(g, c.Text, c.Font, text, on ? Ui.Text : Ui.TextOff, TextFlags);
            if (c.Focused && ((c is RadioButton && ((RadioButton)c).Checked) || c is CheckBox))
            {
                if (folded) ControlPaint.DrawFocusRectangle(g, new Rectangle(at.Left - 2, at.Top - 1, at.Width + 4, at.Height + 2));
                else
                {
                    Size s = TextRenderer.MeasureText(g, c.Text, c.Font, new Size(text.Width, c.Height), TextFormatFlags.NoPadding);
                    ControlPaint.DrawFocusRectangle(g, new Rectangle(text.Left - 2, (c.Height - s.Height) / 2 - 1, Math.Min(s.Width, text.Width) + 4, s.Height + 2));
                }
            }
        }
    }

    sealed class ThemedRadio : RadioButton
    {
        public ThemedRadio() { SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true); }
        protected override void OnPaint(PaintEventArgs e) { Toggle.Paint(e.Graphics, this, true, Checked); }
        protected override void OnEnabledChanged(EventArgs e) { Invalidate(); base.OnEnabledChanged(e); }
    }

    sealed class ThemedCheck : CheckBox
    {
        public ThemedCheck() { SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true); }
        protected override void OnPaint(PaintEventArgs e) { Toggle.Paint(e.Graphics, this, false, Checked); }
        protected override void OnEnabledChanged(EventArgs e) { Invalidate(); base.OnEnabledChanged(e); }
    }
}
