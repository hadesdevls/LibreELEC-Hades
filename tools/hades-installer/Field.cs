// LibreELEC Hades installer for Windows: a place to type something: its name, the box, and what may go in it; and one to choose from a list.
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
            box.SetBounds(Ui.S(18), (Ui.S(High) - tall) / 2, Ui.S(width - 18 - right), tall);
            // (its square, not only its circle, is inside the round end of the capsule)
            if (eye != null) MainForm.R(eye, width - 49, (High - 38) / 2, 38, 38);
            at += High + 5;
            if (note.Text.Length > 0) at = MainForm.T(note, 4, at, width - 8, 18);
            note.Visible = note.Text.Length > 0;
            MainForm.R(this, x, y, width, at);
            return at;
        }
    }

    // The list is that of Windows, inside the same capsule: what is chosen is drawn here, and the arrow is the one of the capsule
    sealed class Choice : Panel
    {
        const int High = 46, Edge = 18, Arrow = 34;
        readonly Say name = new Say();
        readonly Frame frame = new Frame();
        readonly Panel seen = new Panel(); // the part of the list of Windows that is seen: without its edge and its arrow
        readonly Drop box = new Drop();

        sealed class Drop : ComboBox
        {
            public bool Cues { get { return Focused && ShowFocusCues; } }
        }

        sealed class Frame : Panel
        {
            public Drop Of;
            public Frame() { SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true); }
            protected override void OnPaintBackground(PaintEventArgs e)
            {
                Graphics g = e.Graphics;
                g.Clear(Art.Under(this));
                g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
                Art.Fill(g, new RectangleF(0, 0, Width - 0.5f, Height - 0.5f), Ui.Sf(High / 2), BackColor, Ui.Hair, Ui.Sf(1.5f));
                float x = Width - Ui.Sf(28), y = Height / 2f + Ui.Sf(1), k = Ui.Sf(5);
                using (var pen = new Pen(Ui.Soft, Ui.Sf(1.8f)))
                    g.DrawLines(pen, new[] { new PointF(x - k, y - k / 2), new PointF(x, y + k / 2), new PointF(x + k, y - k / 2) });
                if (Of.Cues) Art.Focus(g, Width, Height, Ui.Sf(High / 2));
            }
        }

        public Choice()
        {
            frame.Of = box;
            box.DropDownStyle = ComboBoxStyle.DropDownList;
            box.DrawMode = DrawMode.OwnerDrawFixed;
            box.FlatStyle = FlatStyle.Flat;
            box.MaxDropDownItems = 12;
            box.DrawItem += Draw;
            box.HandleCreated += delegate { Ui.DarkControl(box); };
            box.GotFocus += delegate { frame.Invalidate(); };
            box.LostFocus += delegate { frame.Invalidate(); };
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
            TextRenderer.DrawText(e.Graphics, text, box.Font, room, on ? Ui.PrimaryText : Ui.Text, paper,
                                  TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix);
        }

        public int Arrange(int x, int y, int width)
        {
            BackColor = Parent.BackColor;
            frame.BackColor = box.BackColor = Ui.Field;
            box.ForeColor = name.ForeColor = Ui.Text;
            name.Font = Ui.F(16f, "medium");
            box.Font = Ui.Plain(16.5f);
            MainForm.R(this, x, y, width, 10);
            int at = MainForm.T(name, 4, 0, width - 8, 22) + 5;
            MainForm.R(frame, 0, at, width, High);
            if (box.ItemHeight != Ui.S(30)) box.ItemHeight = Ui.S(30);
            const int edge = 3;
            int wide = Ui.S(width - Edge - Arrow), button = SystemInformation.VerticalScrollBarWidth + 2 * edge, tall = box.Height - 2 * edge;
            seen.BackColor = Ui.Field;
            seen.SetBounds(Ui.S(Edge), (Ui.S(High) - tall) / 2, wide, tall);
            box.SetBounds(-edge, -edge, wide + edge + button, 0, BoundsSpecified.X | BoundsSpecified.Y | BoundsSpecified.Width);
            int most = 0;
            foreach (object o in box.Items) most = Math.Max(most, TextRenderer.MeasureText(Convert.ToString(o), box.Font, Size.Empty, TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix).Width);
            most = Math.Max(box.Width, most + Ui.S(20) + button);
            if (box.DropDownWidth != most) box.DropDownWidth = most;
            at += High;
            MainForm.R(this, x, y, width, at);
            return at;
        }
    }
}
