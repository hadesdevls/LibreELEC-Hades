// LibreELEC Hades installer for Windows: the look (colours, scale, typeface, texts, the mark and the eclipse).
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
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
        public static bool FixedContrast;   // ... and so is whether the colours are those of high contrast
#pragma warning restore 649
        public static bool Dark;            // Windows' "app mode" (the tests set it)

        public static int S(int px) { return (int)Math.Round(px * Scale); }
        public static float Sf(float px) { return px * Scale; }

        // The colours of the mode that is on (Apply). Back: the window; Rail: the bar at the left; Surface: a panel; Surface2: what lies on
        // a panel; Hair: the line around them. Text, Soft, Faint: the words, from the ones that matter most to the ones that matter least.
        // Quiet and QuietHover: a button that is not the main one. Primary and PrimaryText: what is active, chosen or the main button.
        // Focus: the ring around what the keyboard is on. WarmText: the warm of the brand as a colour of words.
        public static Color Back, Rail, Surface, Surface2, Hair, Text, Soft, Faint, Quiet, QuietHover, Primary, PrimaryText, PrimaryHover,
                            Focus, WarmText, Danger, Disabled, DisabledText, Field, On, OnKnob, Off, OffKnob;
        // Those of the black panels, which are black in the light mode too
        public static Color Hero, HeroText, HeroSoft, HeroFaint, HeroWarm, HeroQuiet, HeroQuietHover, HeroHair;
        public static bool Contrast;        // Windows' high contrast: the colours are those that the person chose there, and no picture

        // The brand, from the script that draws its pictures (packages/mediacenter/kodi/brand/src/make-brand-images.py).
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

        // An own colour with a part of another laid over it, as one colour (the controls are not transparent)
        static Color Over(Color under, Color ink, double part) { return Blend(under, ink, (float)part); }

        public static void Apply()
        {
            Contrast = FixedScale ? FixedContrast : SystemInformation.HighContrast;
            if (Contrast)
            {
                Back = Rail = Surface = Surface2 = Field = Hero = Off = SystemColors.Window;
                Text = Soft = Faint = Hair = WarmText = Danger = HeroText = HeroSoft = HeroFaint = HeroWarm = HeroHair = OffKnob = SystemColors.WindowText;
                Quiet = QuietHover = HeroQuiet = HeroQuietHover = Disabled = SystemColors.Window;
                Primary = PrimaryHover = Focus = On = SystemColors.Highlight;
                PrimaryText = OnKnob = SystemColors.HighlightText;
                DisabledText = SystemColors.GrayText;
                return;
            }
            Color ivory = Color.FromArgb(247, 246, 242), night = Color.FromArgb(11, 11, 13);
            Hero = Color.Black;
            HeroText = ivory;
            HeroSoft = Color.FromArgb(214, 216, 221);
            HeroFaint = Color.FromArgb(156, 161, 171);
            HeroWarm = FirstLight;
            HeroQuiet = Over(Color.Black, Color.White, 0.12);
            HeroQuietHover = Over(Color.Black, Color.White, 0.20);
            HeroHair = Over(Color.Black, Color.White, 0.09);
            if (!Dark)
            {
                Back = Color.FromArgb(239, 238, 233);
                Rail = Color.FromArgb(229, 228, 222);
                Surface = Color.White;
                Surface2 = Color.FromArgb(244, 243, 239);
                Hair = Over(Color.White, night, 0.10);
                Text = night;
                Soft = Color.FromArgb(69, 71, 78);
                Faint = Color.FromArgb(94, 97, 106);
                Quiet = Over(Color.White, night, 0.07);
                QuietHover = Over(Color.White, night, 0.14);
                Primary = night;
                PrimaryText = ivory;
                PrimaryHover = Over(night, ivory, 0.18);
                Focus = Color.FromArgb(176, 112, 20);
                WarmText = Color.FromArgb(125, 77, 6);
                Danger = Color.FromArgb(166, 30, 30);
                Disabled = Over(Color.White, night, 0.07);
                DisabledText = Color.FromArgb(110, 112, 120);
                Field = Color.FromArgb(244, 243, 239);
                On = night;
                OnKnob = FirstLight;
                Off = Over(Color.White, night, 0.22);
                OffKnob = Color.White;
            }
            else
            {
                Back = night;
                Rail = Color.FromArgb(16, 17, 20);
                Surface = Color.FromArgb(21, 22, 26);
                Surface2 = Color.FromArgb(29, 31, 36);
                Hair = Over(Surface, Color.White, 0.09);
                Text = ivory;
                Soft = Color.FromArgb(198, 201, 208);
                Faint = Color.FromArgb(156, 161, 171);
                Quiet = Over(Surface, Color.White, 0.09);
                QuietHover = Over(Surface, Color.White, 0.17);
                Primary = ivory;
                PrimaryText = night;
                PrimaryHover = Over(ivory, night, 0.10);
                Focus = FirstLight;
                WarmText = FirstLight;
                Danger = Color.FromArgb(255, 150, 140);
                Disabled = Over(Surface, Color.White, 0.06);
                DisabledText = Color.FromArgb(140, 145, 155);
                Field = Color.FromArgb(29, 31, 36);
                On = FirstLight;
                OnKnob = night;
                Off = Over(Surface, Color.White, 0.20);
                OffKnob = ivory;
            }
        }

        static readonly Dictionary<string, Font> fonts = new Dictionary<string, Font>();

        // The typeface of the window is that of the build, Jost (look/*.ttf, which make-fonts.py makes), carried in the program and given to
        // Windows for this program alone, from memory: nothing is installed. It has the letters of the languages written in Latin and
        // Cyrillic; the other languages, and any text with a letter that it does not have (the name of a drive, of a file), are
        // drawn with Segoe UI, for which Windows brings the rest.
        static readonly System.Drawing.Text.PrivateFontCollection own = new System.Drawing.Text.PrivateFontCollection();
        static Dictionary<string, FontFamily> families;

        [DllImport("gdi32.dll")]
        static extern IntPtr AddFontMemResourceEx(IntPtr font, uint size, IntPtr reserved, out uint count);

        public static readonly string[] FontFiles = { "jost-regular.ttf", "jost-medium.ttf", "jost-semibold.ttf", "jost-digits.ttf" };

        static void LoadFonts()
        {
            families = new Dictionary<string, FontFamily>();
            var piece = new byte[4096];
            try
            {
                foreach (string name in FontFiles)
                    using (System.IO.Stream st = System.Reflection.Assembly.GetExecutingAssembly().GetManifestResourceStream("Hades.Installer." + name))
                    {
                        // (what the two take stays theirs while the program runs)
                        int size = (int)st.Length;
                        IntPtr p = Marshal.AllocCoTaskMem(size);
                        for (int n = 0, r; n < size && (r = st.Read(piece, 0, piece.Length)) > 0; n += r) Marshal.Copy(piece, 0, IntPtr.Add(p, n), r);
                        uint count;
                        AddFontMemResourceEx(p, (uint)size, IntPtr.Zero, out count); // (for the text that GDI draws: TextRenderer)
                        own.AddMemoryFont(p, size);                                  // (for the objects Font of .NET)
                    }
                foreach (FontFamily f in own.Families) families[f.Name] = f;
            }
            catch (Exception) { families.Clear(); } // (Segoe UI draws everything then)
        }

        // Whether Jost has that letter. (Ranges that it has whole, from its table of letters: the self-test compares them with it.)
        public static bool Covers(char c)
        {
            return c < 0x7F || (c >= 0xA0 && c <= 0x17E) || (c >= 0x410 && c <= 0x451) || Others.IndexOf(c) >= 0;
        }

        public const string Others = "\u0401\u0218\u0219\u021A\u021B\u2013\u2014\u2018\u2019\u201A\u201C\u201D\u201E\u2022\u2026\u2039\u203A\u20AC\u2122";

        public static bool Covers(string text)
        {
            if (text != null) foreach (char c in text) if (!Covers(c)) return false;
            return true;
        }

        static bool OwnLetters { get { return L.Language != "ja" && L.Language != "ko" && !L.Language.StartsWith("zh", StringComparison.Ordinal) && !L.Leftward; } }

        // The typeface that Windows has for the letters of the language (Segoe UI has those of Arabic, Hebrew and Persian). It has no Chinese, Japanese or Korean ones: where Windows is in
        // another language, it takes each from the first font that has it, and one word is drawn in two.
        static string Windows
        {
            get
            {
                return L.Language == "zh_cn" ? "Microsoft YaHei UI" : L.Language == "zh_tw" ? "Microsoft JhengHei UI" :
                       L.Language == "ja" ? "Yu Gothic UI" : L.Language == "ko" ? "Malgun Gothic" : "Segoe UI";
            }
        }

        // size: in pixels at 100 %. "": the regular weight; "medium", "semi": heavier; "light": the large digits of the progress.
        public static Font F(float size, string kind = "") { return F(size, kind, OwnLetters); }

        static Font F(float size, string kind, bool jost)
        {
            string windows = Windows;
            string key = (jost ? "j" : windows) + kind + "|" + Math.Round(size * Scale, 2).ToString(System.Globalization.CultureInfo.InvariantCulture);
            Font f;
            if (fonts.TryGetValue(key, out f)) return f;
            if (jost && families == null) LoadFonts();
            FontFamily family;
            string name = "Hades Jost" + (kind == "semi" ? " SemiBold" : kind == "medium" ? " Medium" : kind == "light" ? " Light" : "");
            if (jost && families.TryGetValue(name, out family)) f = new Font(family, size * Scale, FontStyle.Regular, GraphicsUnit.Pixel);
            else
            {
                // (Segoe UI is drawn larger than Jost at the same size: a little smaller, so that both look the same)
                bool heavy = kind == "semi" || kind == "medium", bold = heavy && windows != "Segoe UI" && windows != "Yu Gothic UI"; // (no semibold there)
                name = windows + (heavy && !bold ? " Semibold" : kind != "light" ? "" : windows == "Malgun Gothic" ? " Semilight" : " Light");
                f = new Font(name, size * Scale * 0.93f, bold ? FontStyle.Bold : FontStyle.Regular, GraphicsUnit.Pixel);
                if (f.Name != name) // (a Windows without it)
                {
                    f.Dispose();
                    f = new Font(heavy ? "Segoe UI Semibold" : kind == "light" ? "Segoe UI Light" : "Segoe UI", size * Scale * 0.93f, FontStyle.Regular, GraphicsUnit.Pixel);
                }
            }
            fonts[key] = f;
            return f;
        }

        // ... for the boxes that Windows draws itself (a list that drops down, what is typed): it has every letter there
        public static Font Plain(float size) { return F(size, "", false); }

        // ... and for what may be typed letter by letter from the screen: letters of one width, each one different from the others
        public static Font Letters(float size)
        {
            string key = "letters|" + Math.Round(size * Scale, 2).ToString(System.Globalization.CultureInfo.InvariantCulture);
            Font f;
            if (!fonts.TryGetValue(key, out f)) fonts[key] = f = new Font("Consolas", size * Scale, FontStyle.Regular, GraphicsUnit.Pixel);
            return f;
        }

        // The font to draw that text with: the one given, or its twin of Windows where the text has a letter that Jost has not. (What it is
        // comes from the font itself: 27 at 100 % and 18 at 150 % are the same one.)
        public static Font For(string text, Font font)
        {
            if (Covers(text)) return font;
            string name = font.Name;
            if (!name.StartsWith("Hades Jost", StringComparison.Ordinal)) return font;
            return F(font.Size / Scale, name.EndsWith("SemiBold", StringComparison.Ordinal) ? "semi" : name.EndsWith("Medium", StringComparison.Ordinal) ? "medium" :
                                        name.EndsWith("Light", StringComparison.Ordinal) ? "light" : "", false);
        }

        // Where the tests of the window (--capture) gather the texts that do not fit where they are drawn; null otherwise.
        // A text that does not fit in some language is one that its translation made too long (or a font of that
        // language too tall): the tests compare each language with English, where every text fits or is meant not to.
        public static List<string> Overflows = null;

        // A text drawn in a rectangle (TextRenderer.DrawText), and, for the tests, whether it fits there
        public static void Draw(IDeviceContext g, string text, Font font, Rectangle r, Color color, TextFormatFlags flags)
        {
            font = For(text, font);
            Mirror.Text(g, text, font, r, color, flags);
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
            font = For(text, font);
            return g != null ? TextRenderer.MeasureText(g, text, font, room, flags) : TextRenderer.MeasureText(text, font, room, flags);
        }

        // The width of a text on one line, drawn with these flags
        public static int OneLine(IDeviceContext g, string text, Font font, TextFormatFlags flags)
        {
            return string.IsNullOrEmpty(text) ? 0 : Measure(g, text, font, int.MaxValue, flags & ~TextFormatFlags.WordBreak).Width;
        }

        // ... and its height
        public static int High(IDeviceContext g, string text, Font font, TextFormatFlags flags)
        {
            return string.IsNullOrEmpty(text) ? 0 : Measure(g, text, font, int.MaxValue, flags & ~TextFormatFlags.WordBreak).Height;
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
            return OneLine(null, b.Text, b.Font, PillButton.TextFlags) + S(b.Sign != null ? 36 + 31 : 36);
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
        public static int TextHeight(Label label) { return TextHeight(label, label.ClientSize.Width); }

        // ... at another width than it has (pixels)
        public static int TextHeight(Label label, int width)
        {
            TextFormatFlags flags = TextFormatFlags.WordBreak | TextFormatFlags.TextBoxControl |
                                    (label.UseMnemonic ? TextFormatFlags.Default : TextFormatFlags.NoPrefix);
            return TextRenderer.MeasureText(label.Text, For(label.Text, label.Font), new Size(width - label.Padding.Horizontal, int.MaxValue),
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

        // The eclipse of the build (look/eclipse.jpg, which make-eclipse.py draws with the program of the brand) with the centre of its disc at
        // cx, cy and that radius, in a rectangle that is black where the light does not reach. The part that a control shows is made
        // once for its size and kept by it.
        const float PictureX = 780, PictureY = 505, PictureRadius = 214;

        public static Bitmap Eclipse(int width, int height, float cx, float cy, float radius)
        {
            var piece = new Bitmap(Math.Max(1, width), Math.Max(1, height), System.Drawing.Imaging.PixelFormat.Format24bppRgb);
            using (Graphics g = Graphics.FromImage(piece))
            {
                g.Clear(Color.Black);
                try
                {
                    using (System.IO.Stream st = System.Reflection.Assembly.GetExecutingAssembly().GetManifestResourceStream("Hades.Installer.eclipse.jpg"))
                    using (Image whole = Image.FromStream(st, false, false))
                    {
                        float k = radius / PictureRadius;
                        g.InterpolationMode = InterpolationMode.HighQualityBicubic;
                        g.PixelOffsetMode = PixelOffsetMode.HighQuality;
                        // (only the part that shows is read out of the picture)
                        var to = RectangleF.Intersect(new RectangleF(cx - PictureX * k, cy - PictureY * k, whole.Width * k, whole.Height * k),
                                                      new RectangleF(0, 0, width, height));
                        var from = new RectangleF((to.X - cx) / k + PictureX, (to.Y - cy) / k + PictureY, to.Width / k, to.Height / k);
                        g.DrawImage(whole, to, from, GraphicsUnit.Pixel);
                    }
                }
                catch (Exception e) { Log.Line("the picture of the panels: " + e.Message); } // (black, then)
            }
            return piece;
        }

        // Whether Windows is set to show less motion (Settings, Accessibility, Visual effects, Animation effects)
        [DllImport("user32.dll", SetLastError = true)]
        static extern bool SystemParametersInfo(uint action, uint wparam, out int value, uint how);

        public static bool LessMotion
        {
            get
            {
                int on = 1;
                try { if (!SystemParametersInfo(0x1042, 0, out on, 0)) on = 1; } catch (Exception) { } // SPI_GETCLIENTAREAANIMATION
                return on == 0;
            }
        }

        // The scale to draw at on a display of that scale with that room (its work area): its own, or the most at which the whole
        // window shows. (A window larger than the display had its buttons out of reach.) Never under 80 %.
        public static float Fitted(float scale, Rectangle room)
        {
            float most = Math.Min(room.Width / 1130f, room.Height / 732f);
            return Math.Max(0.8f, Math.Min(scale, most));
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

        // The drop-down list in the dark mode: the parts of Windows that draw it have a dark theme
        // (Windows 10 1809 and later; elsewhere the call fails and they stay as they are).
        public static void DarkControl(Control c)
        {
            if (!Dark || !c.IsHandleCreated) return;
            try { SetWindowTheme(c.Handle, "DarkMode_CFD", null); } catch (Exception) { }
        }

        // The colours of a link
        public static void Link(LinkLabel link)
        {
            link.LinkColor = link.VisitedLinkColor = Contrast ? SystemColors.HotTrack : WarmText;
            link.ActiveLinkColor = Text;
            link.DisabledLinkColor = DisabledText;
            link.LinkBehavior = LinkBehavior.HoverUnderline;
            link.BackColor = Color.Transparent;
        }

        // The scroll bar of a list, dark in the dark mode (as above)
        public static void DarkScroll(Control c)
        {
            if (!c.IsHandleCreated) return;
            try { SetWindowTheme(c.Handle, Dark && !Contrast ? "DarkMode_Explorer" : "Explorer", null); } catch (Exception) { }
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
                // ... and of the colour of the window, with its words in the colour of the words (Windows 11; elsewhere refused as well)
                if (Contrast) return;
                int bar = ColorTranslator.ToWin32(Rail), words = ColorTranslator.ToWin32(Text);
                DwmSetWindowAttribute(handle, 35, ref bar, 4);
                DwmSetWindowAttribute(handle, 36, ref words, 4);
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
}
