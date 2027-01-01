// LibreELEC Hades installer for Windows: a place to type something: its name, the box, and what may go in it; one to choose from a list; and
// one for a number.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Drawing;
using System.Windows.Forms;

namespace Hades.Installer
{
    // The box is that of Windows, inside a capsule. One that takes a password shows dots, and a button at its right shows what was typed.
    // Its sizes are unscaled, as those of the pages (MainForm.R).
    sealed class Field : Panel
    {
        const int High = 46;
        readonly Say name = new Say(), note = new Say();
        readonly Box frame = new Box();
        readonly TextBox box = new TextBox();
        readonly PillButton eye;
        bool wrong;

        public Field(bool secret, int most)
        {
            box.BorderStyle = BorderStyle.None;
            box.MaxLength = most;
            box.TextChanged += delegate { if (Typed != null) Typed(); };
            box.GotFocus += delegate { Colour(); };
            box.LostFocus += delegate { Colour(); };
            frame.Radius = High / 2;
            frame.Cursor = Cursors.IBeam;
            frame.Click += delegate { box.Focus(); };
            frame.Controls.Add(box);
            if (secret)
            {
                box.UseSystemPasswordChar = true;
                eye = new PillButton();
                eye.Sign = "eye";
                eye.Outline = true;
                eye.Cursor = Cursors.Default;
                eye.Click += delegate { box.UseSystemPasswordChar = !box.UseSystemPasswordChar; Words(name.Text, note.Text); };
                frame.Controls.Add(eye);
            }
            Controls.AddRange(new Control[] { name, frame, note });
        }

        // Something was typed
        public Action Typed;

        public string Value { get { return box.Text; } set { if (box.Text != value) box.Text = value ?? ""; } }
        public TextBox Box { get { return box; } }

        public void Words(string of, string may)
        {
            name.Text = box.AccessibleName = of;
            note.Text = box.AccessibleDescription = may;
            if (eye != null) eye.AccessibleName = box.UseSystemPasswordChar ? L.T("Show the password") : L.T("Hide the password");
        }

        // What was typed cannot go: what may go says so in the colour of a notice, once the person is not typing any more
        public bool Wrong { set { if (wrong != value) { wrong = value; Colour(); } } }

        void Colour() { note.ForeColor = !Enabled ? Ui.DisabledText : wrong && !box.Focused ? Ui.WarmText : Ui.Faint; }

        protected override void OnEnabledChanged(EventArgs e) { base.OnEnabledChanged(e); Dress(); }

        void Dress()
        {
            frame.BackColor = box.BackColor = Ui.Field;
            box.ForeColor = Enabled ? Ui.Text : Ui.DisabledText;
            name.ForeColor = Enabled ? Ui.Text : Ui.DisabledText;
            Colour();
        }

        // Laid out at that width, with the colours of now: how tall it is
        public int Arrange(int x, int y, int width)
        {
            BackColor = Parent.BackColor;
            Dress();
            name.Font = Ui.F(16f, "medium");
            note.Font = Ui.F(14.5f);
            box.Font = Ui.Plain(17f);
            MainForm.R(this, x, y, width, 10);
            int at = MainForm.T(name, 4, 0, width - 8, 22) + 5;
            MainForm.R(frame, 0, at, width, High);
            int right = eye != null ? 54 : 18, tall = box.PreferredHeight;
            Mirror.Latin(box);
            Mirror.Put(box, Ui.S(18), (Ui.S(High) - tall) / 2, Ui.S(width - 18 - right), tall);
            // (its square, not only its circle, is inside the round end of the capsule)
            if (eye != null) MainForm.R(eye, width - 49, (High - 38) / 2, 38, 38);
            at += High + 5;
            if (note.Text.Length > 0) at = MainForm.T(note, 4, at, width - 8, 18);
            note.Visible = note.Text.Length > 0;
            MainForm.R(this, x, y, width, at);
            return at;
        }
    }

    // The capsule of a control of Windows, on whatever its parent is, with the ring of the keyboard when that control has it
    sealed class Capsule : Panel
    {
        public const int High = 46;     // unscaled
        public bool Arrow;              // one that drops down
        public Func<bool> Cues;         // whether the ring shows

        public Capsule() { SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true); }

        protected override void OnPaintBackground(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.Clear(Art.Under(this));
            g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
            Art.Fill(g, new RectangleF(0, 0, Width - 0.5f, Height - 0.5f), Ui.Sf(High / 2), BackColor, Ui.Hair, Ui.Sf(1.5f));
            if (Arrow)
            {
                float x = Mirror.On ? Ui.Sf(28) : Width - Ui.Sf(28), y = Height / 2f + Ui.Sf(1), k = Ui.Sf(5);
                using (var pen = new Pen(Ui.Soft, Ui.Sf(1.8f)))
                    g.DrawLines(pen, new[] { new PointF(x - k, y - k / 2), new PointF(x, y + k / 2), new PointF(x + k, y - k / 2) });
            }
            if (Cues()) Art.Focus(g, Width, Height, Ui.Sf(High / 2));
        }
    }

    // The list is that of Windows, inside the same capsule: what is chosen is drawn here, and the arrow is the one of the capsule
    sealed class Choice : Panel
    {
        const int High = Capsule.High, Edge = 18, Arrow = 34;
        readonly Say name = new Say();
        readonly Capsule frame = new Capsule();
        readonly Panel seen = new Panel(); // the part of the list of Windows that is seen: without its edge and its arrow
        readonly Drop box = new Drop();

        sealed class Drop : ComboBox
        {
            public bool Cues { get { return Focused && ShowFocusCues; } }
        }

        public Choice()
        {
            frame.Arrow = true;
            frame.Cues = () => box.Cues;
            box.DropDownStyle = ComboBoxStyle.DropDownList;
            box.DrawMode = DrawMode.OwnerDrawFixed;
            box.FlatStyle = FlatStyle.Flat;
            box.MaxDropDownItems = 12;
            box.DrawItem += Draw;
            box.HandleCreated += delegate { Ui.DarkControl(box); };
            box.GotFocus += delegate { frame.Invalidate(); };
            box.LostFocus += delegate { frame.Invalidate(); };
            box.EnabledChanged += delegate { name.ForeColor = box.Enabled ? Ui.Text : Ui.Faint; frame.Invalidate(); box.Invalidate(); };
            box.SelectedIndexChanged += delegate { if (Chosen != null) Chosen(); };
            frame.Click += delegate { box.Focus(); box.DroppedDown = true; };
            seen.Controls.Add(box);
            frame.Controls.Add(seen);
            Controls.AddRange(new Control[] { name, frame });
        }

        // Something was chosen
        public Action Chosen;

        public ComboBox Box { get { return box; } }

        public void Words(string of) { name.Text = box.AccessibleName = of; }

        void Draw(object sender, DrawItemEventArgs e)
        {
            bool closed = (e.State & DrawItemState.ComboBoxEdit) != 0, on = !closed && (e.State & DrawItemState.Selected) != 0;
            Color paper = on ? Ui.Primary : closed ? Ui.Field : Ui.Surface;
            using (var b = new SolidBrush(paper)) e.Graphics.FillRectangle(b, e.Bounds);
            if (e.Index < 0) return;
            Rectangle room = e.Bounds;
            if (!closed) { room.X += Ui.S(12); room.Width -= Ui.S(16); }
            string text = Convert.ToString(box.Items[e.Index]);
            using (Mirror.Of(e.Graphics, e.Bounds.Width, e.Bounds.X))
                Ui.Draw(e.Graphics, text, Ui.F(16.5f), room, on ? Ui.PrimaryText : box.Enabled ? Ui.Text : Ui.Faint,
                            TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);
        }

        // How tall its name is at that width
        public int Head(int width)
        {
            name.Font = Ui.F(16f, "medium");
            return MainForm.Tall(name, width - 8, 22);
        }

        // head: how tall its name is given, where the one of another next to it is taller. (Each part goes straight to its place: what stays
        // where it was is not moved, nor drawn, again.)
        public int Arrange(int x, int y, int width, int head = 22)
        {
            BackColor = Parent.BackColor;
            frame.BackColor = box.BackColor = Ui.Field;
            box.ForeColor = Ui.Text;
            name.ForeColor = box.Enabled ? Ui.Text : Ui.Faint;
            head = Math.Max(head, Head(width));
            box.Font = Ui.Plain(16.5f);
            int at = MainForm.T(name, 4, 0, width - 8, head) + 5;
            MainForm.R(frame, 0, at, width, High);
            if (box.ItemHeight != Ui.S(30)) box.ItemHeight = Ui.S(30);
            const int edge = 3;
            int wide = Ui.S(width - Edge - Arrow), button = SystemInformation.VerticalScrollBarWidth + 2 * edge, tall = box.Height - 2 * edge;
            seen.BackColor = Ui.Field;
            Mirror.Put(seen, Ui.S(Edge), (Ui.S(High) - tall) / 2, wide, tall);
            Mirror.Put(box, -edge, -edge, wide + edge + button, 0, BoundsSpecified.X | BoundsSpecified.Y | BoundsSpecified.Width);
            int most = 0;
            foreach (object o in box.Items) most = Math.Max(most, TextRenderer.MeasureText(Convert.ToString(o), box.Font, Size.Empty, TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix).Width);
            most = Math.Max(box.Width, most + Ui.S(20) + button);
            if (box.DropDownWidth != most) box.DropDownWidth = most;
            at += High;
            MainForm.R(this, x, y, width, at);
            return at;
        }
    }

    // A whole number with its unit. The box is that of Windows, inside the same capsule, between two buttons that make it one less and one more
    // (held down, faster). In the box, the arrows and the wheel do that too, and Page Up and Page Down go ten by ten. What is typed counts as
    // soon as it is one of those that may be; what is not goes to the nearest of them when the box is left, or with Enter.
    sealed class Amount : Panel
    {
        const int High = Capsule.High, Round = 38;
        readonly Say name = new Say(), unit = new Say();
        readonly Capsule frame = new Capsule();
        readonly Digits box = new Digits();
        readonly PillButton less = new PillButton(), more = new PillButton();
        readonly Timer held = new Timer();
        int least, most, value;
        int way, steps;         // which button is held down (-1, 1), and how many times it has counted
        bool telling;           // the number is being written here: nobody is typing

        sealed class Digits : TextBox
        {
            public Amount Of;
            public bool Cues { get { return Focused && ShowFocusCues; } }

            protected override void OnKeyDown(KeyEventArgs e)
            {
                int by = e.Modifiers != Keys.None ? 0 : e.KeyCode == Keys.Up ? 1 : e.KeyCode == Keys.Down ? -1 : e.KeyCode == Keys.PageUp ? 10 : e.KeyCode == Keys.PageDown ? -10 : 0;
                if (by != 0) Of.Step(by);
                else if (e.KeyCode == Keys.Enter) Of.Settle();
                if (by != 0 || e.KeyCode == Keys.Enter) e.Handled = e.SuppressKeyPress = true;
                base.OnKeyDown(e);
            }

            protected override void OnKeyPress(KeyPressEventArgs e)
            {
                if (!char.IsControl(e.KeyChar) && (e.KeyChar < '0' || e.KeyChar > '9')) e.Handled = true;
                base.OnKeyPress(e);
            }

            protected override void OnMouseWheel(MouseEventArgs e)
            {
                if (e.Delta != 0) Of.Step(e.Delta > 0 ? 1 : -1);
                base.OnMouseWheel(e);
            }
        }

        public Amount(string of)
        {
            unit.Text = of;
            unit.Fixed = true;
            box.Of = this;
            box.RightToLeft = RightToLeft.No; // (a number and its unit are written from left to right in every language)
            box.BorderStyle = BorderStyle.None;
            box.TextAlign = HorizontalAlignment.Right;
            box.MaxLength = 5;
            box.AccessibleRole = AccessibleRole.SpinButton;
            box.TextChanged += delegate
            {
                int n;
                if (telling) return;
                if (int.TryParse(box.Text, out n) && n >= least && n <= most) Take(n, false);
                Dress();
            };
            box.GotFocus += delegate { frame.Invalidate(); };
            box.LostFocus += delegate { Settle(); frame.Invalidate(); };
            frame.Cues = () => box.Cues;
            frame.Cursor = Cursors.IBeam;
            frame.Click += delegate { box.Focus(); };
            unit.Click += delegate { box.Focus(); };
            less.Sign = "less";
            more.Sign = "more";
            foreach (PillButton b in new[] { less, more })
            {
                int by = b == more ? 1 : -1;
                b.Outline = true;
                b.TabStop = false;  // (the keyboard has the arrows in the box)
                b.Cursor = Cursors.Default;
                b.MouseDown += delegate(object s, MouseEventArgs e) { if (e.Button == MouseButtons.Left) Hold(by); };
                b.MouseUp += delegate { Hold(0); };
                b.EnabledChanged += delegate { if (!b.Enabled) Hold(0); };
                // (the click of a button that was held down counted already)
                b.Click += delegate { if (steps == 0) Step(by); };
            }
            held.Tick += delegate
            {
                held.Interval = 70;
                ++steps;
                // (one by one at first, and then to the next ten)
                Step(steps <= 10 ? way : way > 0 ? 10 - value % 10 : value % 10 == 0 ? -10 : -(value % 10));
            };
            frame.Controls.AddRange(new Control[] { less, box, unit, more });
            Controls.AddRange(new Control[] { name, frame });
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing) held.Dispose();
            base.Dispose(disposing);
        }

        // The number is another
        public Action Changed;

        public int Value { get { return value; } }
        public int Least { get { return least; } }
        public int Most { get { return most; } }
        public TextBox Box { get { return box; } }

        // Which may be, and which it is now
        public void Range(int least, int most, int now)
        {
            this.least = least;
            this.most = Math.Max(least, most);
            Take(now, true);
        }

        // of: its name; less, more: what a screen reader says of its two buttons
        public void Words(string of, string less, string more)
        {
            name.Text = of;
            box.AccessibleName = of.TrimEnd(' ', ':', '\uFF1A', '\u00A0') + " (" + unit.Text + ")";
            this.less.AccessibleName = less;
            this.more.AccessibleName = more;
        }

        void Hold(int by)
        {
            held.Stop();
            way = by;
            // (after the click that comes with letting it go: MouseUp is raised behind Click)
            steps = 0;
            if (by == 0) return;
            held.Interval = 400;
            held.Start();
        }

        public void Step(int by) { Take(Typed() + by, true); }

        // What is in the box, when it is a number; else the one of before
        int Typed()
        {
            int n;
            return int.TryParse(box.Text, out n) ? n : value;
        }

        // What was typed counts from now on, or the nearest that may be
        public void Settle() { Take(Typed(), true); }

        void Take(int n, bool write)
        {
            n = Math.Max(least, Math.Min(most, n));
            bool another = n != value;
            value = n;
            string text = n.ToString(System.Globalization.CultureInfo.InvariantCulture);
            if (write && box.Text != text)
            {
                telling = true;
                box.Text = text;
                box.SelectionStart = text.Length;
                telling = false;
            }
            less.Enabled = n > least;
            more.Enabled = n < most;
            if (write) Dress();
            if (another && Changed != null) Changed();
        }

        protected override void OnEnabledChanged(EventArgs e) { base.OnEnabledChanged(e); Dress(); }

        void Dress()
        {
            frame.BackColor = box.BackColor = Ui.Field;
            name.ForeColor = Enabled ? Ui.Text : Ui.DisabledText;
            unit.ForeColor = Enabled ? Ui.Soft : Ui.DisabledText;
            // (one that cannot be is in the colour of a notice until the box is left)
            box.ForeColor = !Enabled ? Ui.DisabledText : Typed() == value ? Ui.Text : Ui.WarmText;
        }

        public int Head(int width)
        {
            name.Font = Ui.F(16f, "medium");
            return MainForm.Tall(name, width - 8, 22);
        }

        // (as Choice.Arrange)
        public int Arrange(int x, int y, int width, int head = 22)
        {
            BackColor = Parent.BackColor;
            Dress();
            head = Math.Max(head, Head(width));
            box.Font = unit.Font = Ui.F(18f, "medium");
            int at = MainForm.T(name, 4, 0, width - 8, head) + 5;
            MainForm.R(frame, 0, at, width, High);
            // (the squares of the buttons, not only their circles, are inside the round ends of the capsule)
            MainForm.R(less, 13, (High - Round) / 2, Round, Round);
            MainForm.R(more, width - 13 - Round, (High - Round) / 2, Round, Round);
            const TextFormatFlags flags = TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix | TextFormatFlags.SingleLine;
            int digits = Ui.OneLine(null, new string('0', most.ToString().Length), box.Font, flags) + Ui.S(6),
                letters = Ui.OneLine(null, unit.Text, unit.Font, flags) + Ui.S(8), tall = box.PreferredHeight;
            int left = (Ui.S(width) - digits - letters) / 2, top = (Ui.S(High) - tall) / 2 + Ui.S(2); // (a line has more room under its letters)
            box.SetBounds(left, top, digits, tall);
            // (the letters of Chinese, Japanese and Korean are taller than the box of Windows)
            unit.SetBounds(left + digits + Ui.S(1), top, letters, Math.Max(tall, Ui.High(null, unit.Text, unit.Font, flags)));
            at += High;
            MainForm.R(this, x, y, width, at);
            return at;
        }
    }
}
