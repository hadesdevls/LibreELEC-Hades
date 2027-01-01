// LibreELEC Hades installer for Windows: the window in the languages that are written from right to left (Arabic, Hebrew, Persian).
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Runtime.CompilerServices;
using System.Text;
using System.Windows.Forms;

namespace Hades.Installer
{
    // In those languages a window is the other way round: what comes first is at the right. Every place and every drawing is still worked out
    // here from left to right, once, for every language, and is turned round where it is put (Put) or drawn (Of).
    //
    // Windows turns the windows themselves (the title bar with its buttons, and where what they hold directly goes: Turn), but not what a panel
    // holds nor what a control draws: a panel that Windows turned would draw some of it turned and some not. That is what this does.
    sealed class Mirror : IDisposable
    {
        public static bool On { get { return L.Leftward; } }

        // ---- where things go

        // Where a control was put, from left to right (pixels)
        sealed class Spot
        {
            public int X;
            public Control Holder;      // whose width is watched
        }

        static readonly ConditionalWeakTable<Control, Spot> spots = new ConditionalWeakTable<Control, Spot>();

        // SetBounds, turned round in those languages. A control goes straight to its place, and there again when its width changes, or that of
        // what holds it.
        public static void Put(Control c, int x, int y, int width, int height, BoundsSpecified what = BoundsSpecified.All)
        {
            Spot spot;
            if (!spots.TryGetValue(c, out spot))
            {
                spot = new Spot();
                spots.Add(c, spot);
                c.SizeChanged += delegate { Again(c); };
                c.ParentChanged += delegate { Watch(c); };
            }
            spot.X = x;
            Watch(c);
            c.SetBounds(Side(c, x, width), y, width, height, what);
        }

        static void Watch(Control c)
        {
            Spot spot;
            if (c.Parent == null || !spots.TryGetValue(c, out spot) || spot.Holder == c.Parent) return;
            spot.Holder = c.Parent;
            Control holder = c.Parent;
            holder.ClientSizeChanged += delegate { if (c.Parent == holder) Again(c); };
            Again(c);
        }

        static void Again(Control c)
        {
            Spot spot;
            if (!spots.TryGetValue(c, out spot)) return;
            int at = Side(c, spot.X, c.Width);
            if (c.Left != at) c.Left = at;
        }

        static int Side(Control c, int x, int width)
        {
            return On && c.Parent != null && !(c.Parent is Form) ? c.Parent.ClientSize.Width - x - width : x;
        }

        // A window in the direction of the language of now, with all that is in it. (Windows makes it again when the direction changes.)
        public static void Turn(Form form)
        {
            RightToLeft way = On ? RightToLeft.Yes : RightToLeft.No;
            if (form.RightToLeft == way && form.RightToLeftLayout == On) return;
            form.RightToLeftLayout = On;
            form.RightToLeft = way;
            All(form);
        }

        static void All(Control of)
        {
            foreach (Control c in of.Controls) { Again(c); All(c); }
        }

        // A box where what is typed is written from left to right in every language (a password, an address, the name of a network), at the side
        // where the lines of the language start
        public static void Latin(TextBox box)
        {
            box.RightToLeft = RightToLeft.No;
            box.TextAlign = On ? HorizontalAlignment.Right : HorizontalAlignment.Left;
        }

        // ---- what is drawn

        static Mirror now;              // the drawing that is being turned round
        readonly Graphics g;
        readonly Matrix straight;       // how that surface was
        readonly float ends;            // the left end of what is turned, and its right one, added
        readonly Mirror outer;

        // What a control draws until this is disposed, on its whole width, or from x on: turned round in those languages. null, for "using", in
        // the others.
        public static Mirror Of(Graphics g, float width, float x = 0) { return On ? new Mirror(g, x, width) : null; }

        Mirror(Graphics g, float x, float width)
        {
            this.g = g;
            ends = 2 * x + width;
            straight = g.Transform;
            using (Matrix turned = straight.Clone())
            {
                turned.Multiply(new Matrix(-1, 0, 0, 1, ends, 0));
                g.Transform = turned;
            }
            outer = now;
            now = this;
        }

        public void Dispose()
        {
            now = outer;
            g.Transform = straight;
            straight.Dispose();
        }

        // Something that is the same in every language (a picture, the mark, most of the icons), where x is the left end of its place and width how
        // wide it is: its place is the turned one, and it is drawn as it is. Where it is drawn; before: what Graphics.Restore puts back after it.
        public static float Still(Graphics g, float x, float width, out GraphicsState before)
        {
            before = g.Save();
            if (now == null || now.g != g) return x;
            g.Transform = now.straight;
            return now.ends - x - width;
        }

        // A text drawn in a rectangle (TextRenderer.DrawText), at the side and in the reading order of the language
        public static void Text(IDeviceContext to, string text, Font font, Rectangle r, Color color, TextFormatFlags flags)
        {
            if (!On) { TextRenderer.DrawText(to, text, font, r, color, flags); return; }
            if ((flags & TextFormatFlags.Right) != 0) flags &= ~TextFormatFlags.Right;
            else if ((flags & TextFormatFlags.HorizontalCenter) == 0) flags |= TextFormatFlags.Right;
            // (a text with nothing of the language, the name of a drive for one, is read from left to right, at the same side)
            if (!L.Latin(text)) flags |= TextFormatFlags.RightToLeft;
            if ((flags & TextFormatFlags.WordBreak) != 0) text = Lines(to, text, font, r.Width, flags);
            if (now == null || !ReferenceEquals(now.g, to)) { TextRenderer.DrawText(to, text, font, r, color, flags); return; }
            r.X = (int)Math.Round(now.ends) - r.X - r.Width;
            using (Matrix turned = now.g.Transform)
            {
                now.g.Transform = now.straight;
                TextRenderer.DrawText(to, text, font, r, color, flags);
                now.g.Transform = turned;
            }
        }

        // A text broken where Windows breaks it (as many words in each line as fit), but without the space that it leaves at the start of a line of
        // those languages when the line before is full, which moves that line in
        static string Lines(IDeviceContext to, string text, Font font, int width, TextFormatFlags flags)
        {
            flags &= ~(TextFormatFlags.WordBreak | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis);
            var most = new Size(int.MaxValue, int.MaxValue);
            if (TextRenderer.MeasureText(to, text, font, most, flags).Width <= width) return text;
            var all = new StringBuilder();
            int lines = 0;
            foreach (string paragraph in text.Replace("\r\n", "\n").Split('\n'))
            {
                string line = null;
                foreach (string word in paragraph.Split(' '))
                {
                    string longer = line == null ? word : line + " " + word;
                    if (line != null && TextRenderer.MeasureText(to, longer, font, most, flags).Width > width)
                    {
                        all.Append(line).Append('\n');
                        ++lines;
                        longer = word;
                    }
                    line = longer;
                }
                all.Append(line).Append('\n');
                ++lines;
            }
            // (the room was measured with the lines of Windows: where these are more, they stay as Windows breaks them)
            int one = TextRenderer.MeasureText(to, "0", font, most, flags).Height;
            return lines * one <= TextRenderer.MeasureText(to, text, font, new Size(width, int.MaxValue), flags | TextFormatFlags.WordBreak).Height
                       ? all.ToString(0, all.Length - 1) : text;
        }

        // The message boxes of Windows
        public static MessageBoxOptions Boxes { get { return On ? MessageBoxOptions.RtlReading | MessageBoxOptions.RightAlign : 0; } }
    }
}
