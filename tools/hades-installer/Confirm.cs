// LibreELEC Hades installer for Windows: the question before something is written.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Windows.Forms;

namespace Hades.Installer
{
    // "Type ERASE to go on."
    sealed class ConfirmForm : Form
    {
        readonly TextBox box = new TextBox();
        readonly PillButton ok = new PillButton(), cancel = new PillButton();
        readonly Label what = new Label();
        readonly Panel top = new Panel();
        readonly string banner, word;
        readonly bool danger;

        // word: what has to be typed before the button of the action can be pressed. null: nothing is typed
        // (a second question about something that was confirmed that way already), and it is Cancel that
        // the Enter key presses.
        public ConfirmForm(string banner, bool danger, string details, string word, string action)
        {
            bool typed = word != null;
            this.banner = banner;
            this.word = word;
            this.danger = danger;
            Text = L.T("Confirm");
            Font = Ui.F(13f);
            BackColor = Ui.Back;
            ForeColor = Ui.Text;
            FormBorderStyle = FormBorderStyle.FixedDialog;
            MaximizeBox = MinimizeBox = false;
            ShowIcon = false;
            StartPosition = FormStartPosition.CenterParent;
            AutoScaleMode = AutoScaleMode.None;
            int width = 560, inner = width - 48;
            // as tall as what it has to say
            int say = TextRenderer.MeasureText(details, Font, new Size(Ui.S(inner), 0), TextFormatFlags.WordBreak).Height;
            say = Math.Max(Ui.S(60), say + Ui.S(6));
            // the banner: its words on one line, or on two where a translation does not fit on one (PaintBanner), and taller where
            // even those do not fit in it
            int head = Ui.S(56), words = Ui.S(width) - Ui.S(80);
            if (Ui.OneLine(null, banner, Ui.F(17f, "semi"), BannerFlags) > words)
                head = Math.Max(head, Ui.LinesHeight(null, banner, Ui.F(17f, "semi"), words, BannerFlags) + Ui.S(12));
            int y = Ui.S(56 + 18) + head - Ui.S(56);
            ClientSize = new Size(Ui.S(width), y + say + (typed ? Ui.S(14 + 24 + 4 + 30) : 0) + Ui.S(18 + 40 + 22));

            top.SetBounds(0, 0, Ui.S(width), head);
            top.BackColor = danger ? Color.FromArgb(150, 28, 30) : Ui.Ink;
            top.Paint += PaintBanner;

            what.Text = details;
            what.ForeColor = Ui.Text;
            what.SetBounds(Ui.S(24), y, Ui.S(inner), say);
            y += say;

            var ask = new Label();
            ask.Text = L.F("To continue, type {0}:", word);
            ask.Font = Ui.F(13f, "semi");
            ask.SetBounds(Ui.S(24), y + Ui.S(14), Ui.S(inner), Ui.S(24));
            box.Font = Ui.F(15f);
            box.BackColor = Ui.Field;
            box.ForeColor = Ui.Text;
            box.SetBounds(Ui.S(24), y + Ui.S(14 + 28), Ui.S(220), Ui.S(30));
            box.CharacterCasing = CharacterCasing.Upper;
            box.TextChanged += delegate { ok.Enabled = L.Typed(box.Text, word); };
            ask.Visible = box.Visible = typed;
            if (typed) y += Ui.S(14 + 24 + 4 + 30);

            y += Ui.S(18);
            ok.Text = action;
            ok.Enabled = !typed;
            ok.DialogResult = DialogResult.OK;
            ok.Font = Ui.F(14f, "semi");
            ok.BackColor = danger ? Ui.Danger : Ui.Primary;
            ok.ForeColor = danger ? Color.White : Ui.PrimaryText;
            ok.SetBounds(Ui.S(width - 24 - 108 - 10 - 210), y, Ui.S(210), Ui.S(40));
            cancel.Text = L.T("Cancel");
            cancel.DialogResult = DialogResult.Cancel;
            cancel.Font = Ui.F(14f);
            cancel.Outline = true;
            cancel.ForeColor = Ui.Text;
            cancel.SetBounds(Ui.S(width - 24 - 108), y, Ui.S(108), Ui.S(40));
            // each button as wide as its text, towards the left, up to the margin (past it the text of the action goes on two lines)
            int gap = cancel.Left - ok.Right;
            int grow = Math.Max(0, Ui.ButtonWidth(cancel) - cancel.Width);
            if (grow > 0) cancel.SetBounds(cancel.Left - grow, y, cancel.Width + grow, cancel.Height);
            int right = cancel.Left - gap, left = Math.Max(Ui.S(24), right - Math.Max(ok.Width, Ui.ButtonWidth(ok)));
            if (left != ok.Left || right != ok.Right) ok.SetBounds(left, y, right - left, ok.Height);
            AcceptButton = typed ? ok : cancel;
            CancelButton = cancel;
            Controls.AddRange(new Control[] { what, ask, box, ok, cancel, top });
            if (!typed) ActiveControl = cancel;
        }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            Ui.DarkTitleBar(Handle);
        }

        void PaintBanner(object sender, PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
            if (!danger) Ui.DrawMark(g, Ui.Sf(36), top.Height / 2f, Ui.Sf(11), Ui.Disc, true, false);
            else
            {
                // a triangle with a bar and a point: this one erases
                float cx = Ui.Sf(36), cy = top.Height / 2f, s = Ui.Sf(13);
                using (var pen = new Pen(Color.White, Math.Max(1.5f, Ui.Sf(2f))) { LineJoin = System.Drawing.Drawing2D.LineJoin.Round })
                {
                    g.DrawPolygon(pen, new[] { new PointF(cx, cy - s), new PointF(cx + s * 1.15f, cy + s * 0.85f), new PointF(cx - s * 1.15f, cy + s * 0.85f) });
                    g.DrawLine(pen, cx, cy - s * 0.3f, cx, cy + s * 0.3f);
                }
                using (var b = new SolidBrush(Color.White)) g.FillEllipse(b, cx - Ui.Sf(1.3f), cy + s * 0.5f, Ui.Sf(2.6f), Ui.Sf(2.6f));
            }
            Ui.DrawFolded(g, banner, Ui.F(17f, "semi"), new Rectangle(Ui.S(64), 0, top.Width - Ui.S(80), top.Height), Color.White, BannerFlags);
        }

        const TextFormatFlags BannerFlags = TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis |
                                            TextFormatFlags.NoPadding;

        // (for the tests) whether the button of the action can be pressed without typing anything, whether
        // the Enter key presses it, and what the question says
        // (the Enter key presses the button that has the focus, and where none has it, the default one)
        public bool ActionReady { get { return ok.Enabled; } }
        public bool EnterActs { get { return AcceptButton == ok && ActiveControl != cancel; } }
        public bool EnterCancels { get { return AcceptButton == cancel && ActiveControl == cancel; } }
        public string Said { get { return what.Text; } }
#if HADES_TESTS
        // ... and the answer of a person who wants it: the word is typed and the button pressed. What was typed.
        public string AnswerYes()
        {
            if (word != null) box.Text = word;
            ok.PerformClick();
            return word ?? "(nothing)";
        }
#endif
    }
}
