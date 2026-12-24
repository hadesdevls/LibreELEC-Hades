// LibreELEC Hades installer for Windows: the window (MainForm), where each thing goes and how it is drawn.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Drawing;
using System.Windows.Forms;

namespace Hades.Installer
{
    // Where each thing goes and how it is drawn
    sealed partial class MainForm
    {
        void LayoutAll()
        {
            int T = Top0;
            windowHigh = WindowHeight;
            SuspendLayout();
            Font = Ui.F(13f);
            ClientSize = new Size(Ui.S(X0 + 760), Ui.S(windowHigh));
            header.BackColor = Ui.Ink;
            header.SetBounds(0, 0, Ui.S(216), Ui.S(windowHigh));
            language.Font = Ui.F(13f);
            language.LinkColor = language.VisitedLinkColor = Ui.InkSoft;
            language.ActiveLinkColor = Color.White;
            language.DisabledLinkColor = Color.FromArgb(128, 134, 150);
            R(language, 24, windowHigh - 44, 168, 22);
            language.TextAlign = ContentAlignment.MiddleLeft;
            restart.Font = Ui.F(12.5f);
            restart.LinkColor = restart.VisitedLinkColor = Ui.InkSoft;
            restart.ActiveLinkColor = Color.White;
            R(restart, 24, windowHigh - 92, 180, 42);

            one.Numbered = two.Numbered = false; // the steps are numbered in the bar at the side
            B(one, 24, T, 560, 28);
            one.Font = two.Font = Ui.F(15f, "semi");
            imageLabel.Font = Ui.F(13f);
            B(imageLabel, 24, T + 30, 564, 38);
            B(imageButton, 596, T - 2, 140, 32);
            imageButton.Font = Ui.F(13f);
            B(download, 596, T + 36, 140, 22);
            download.TextAlign = ContentAlignment.MiddleCenter;
            download.LinkColor = download.VisitedLinkColor = Ui.Dark ? Ui.WarmText : Color.FromArgb(40, 80, 170);
            download.ActiveLinkColor = Ui.Text;
            line1.BackColor = Ui.Hair;
            B(line1, 24, T + 72, 712, 1);
            B(two, 24, T + 82, 560, 28);
            B(usb, 26, T + 114, 300, 24);
            B(inside, 336, T + 114, 400, 24);
            usb.ForeColor = inside.ForeColor = Ui.Text;
            B(listFrame, 24, T + 142, 712, 134);
            listFrame.BackColor = Ui.Hair;
            listFrame.Padding = new Padding(1);
            list.BackColor = Ui.Back;
            list.ItemHeight = Ui.S(66);
            B(missing, 24, T + 286, 300, 22);
            missing.LinkColor = missing.VisitedLinkColor = Ui.Dark ? Ui.WarmText : Color.FromArgb(40, 80, 170);
            missing.ActiveLinkColor = Ui.Text;
            missing.DisabledLinkColor = Ui.TextOff;
            B(refresh, 606, T + 282, 130, 30);
            refresh.Font = Ui.F(13f);

            B(options, 24, T + 318, 712, 194);
            B(stages, 24, T + 320, 712, 150);
            stages.Visible = false;
            R(notice, 0, 0, 712, 60);
            notice.Padding = new Padding(Ui.S(16), Ui.S(8), Ui.S(10), Ui.S(8));
            notice.BackColor = Ui.CalloutBack;
            notice.ForeColor = Ui.Dark ? Ui.Text : Color.FromArgb(70, 50, 10);
            notice.Bar = Ui.CalloutBar;
            // (where the row of the restart goes, and the size of the notice, are set by UpdateState: they depend on what is chosen)
            restartButton.Font = doneRestart.Font = Ui.F(13f);
            restartButton.ForeColor = doneRestart.ForeColor = Ui.Text;
            restartShortcut.Font = doneShortcut.Font = Ui.F(13f);
            restartShortcut.ForeColor = doneShortcut.ForeColor = Ui.Text;
            R(beside, 2, 0, 330, 24);
            R(whole, 338, 0, 330, 24);
            beside.ForeColor = whole.ForeColor = Ui.Text;
            R(explain, 0, 28, 712, 102);
            explain.BackColor = Ui.Surface;
            explain.ForeColor = Ui.Text;
            explain.Bar = Ui.Hair;
            explain.Padding = new Padding(Ui.S(16), Ui.S(6), Ui.S(8), Ui.S(5));
            R(volumeLabel, 0, 142, 176, 22);
            R(volumeBox, 178, 138, 250, 26);
            R(sizeLabel, 446, 142, 132, 22);
            R(sizeBox, 580, 139, 72, 26);
            R(sizeUnit, 656, 142, 50, 22);
            R(remove, 0, 172, 400, 22);
            volumeLabel.ForeColor = sizeLabel.ForeColor = sizeUnit.ForeColor = Ui.Text;
            volumeBox.BackColor = sizeBox.BackColor = Ui.Field;
            volumeBox.ForeColor = sizeBox.ForeColor = Ui.Text;
            volumeBox.FlatStyle = FlatStyle.Standard;
            remove.LinkColor = remove.VisitedLinkColor = Ui.Dark ? Ui.WarmText : Color.FromArgb(40, 80, 170);
            remove.ActiveLinkColor = Ui.Text;
            remove.DisabledLinkColor = Ui.TextOff;

            B(secureBox, 26, T + 512, 710, 22);
            secureBox.ForeColor = Ui.Text;
            B(diagnostics, 26, T + 534, 710, 22);
            diagnostics.ForeColor = Ui.Text;
            B(bar, 24, T + 560, 712, 16);
            B(status, 24, T + 578, 712, 22);
            status.ForeColor = Ui.Soft;

            go.Font = Ui.F(15f, "semi");
            go.ForeColor = Ui.PrimaryText;
            update.Font = go.Font;
            update.ForeColor = Color.White;
            update.BackColor = Ui.Green;
            B(update, 24, T + 604, 372, 46);
            B(go, 24, T + 604, 712, 46); // (UpdateState sets where it is)

            donePanel.SetBounds(Ui.S(X0), 0, Ui.S(760), Ui.S(windowHigh));
            donePanel.BackColor = Ui.Back;
            if (donePanel.Visible) BuildDone();
            close.Font = Ui.F(13f);
            close.Outline = true;
            close.ForeColor = Ui.Text;
            BackColor = Ui.Back;
            ResumeLayout(true);
            header.Invalidate();
        }

        // The bar at the side: the mark, the name and the three steps.
        void PaintHeader(object sender, PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
            Color text = Ui.InkText, soft = Ui.InkSoft;
            using (var b = new System.Drawing.Drawing2D.LinearGradientBrush(new Rectangle(0, 0, header.Width, header.Height),
                       Ui.Ink, Color.FromArgb(18, 20, 28), System.Drawing.Drawing2D.LinearGradientMode.Vertical))
                g.FillRectangle(b, 0, 0, header.Width, header.Height);
            Ui.DrawMark(g, header.Width / 2f, Ui.Sf(92), Ui.Sf(40), Ui.Disc, true, true);
            string small = "LibreELEC", big = "HADES";
            Font fs = Ui.F(12f, "semi"), fb = Ui.F(36f, "light");
            float ws = MeasureTracked(g, small, fs, 0.42f), wb = MeasureTracked(g, big, fb, 0.34f);
            Ui.DrawTracked(g, small, fs, soft, (header.Width - ws) / 2f, Ui.Sf(160), 0.42f);
            Ui.DrawTracked(g, big, fb, text, (header.Width - wb) / 2f, Ui.Sf(180), 0.34f);
            Ui.Draw(g, L.T("Installer"), Ui.F(12.5f), new Rectangle(0, Ui.S(236), header.Width, Ui.S(20)), soft,
                                  TextFormatFlags.HorizontalCenter | TextFormatFlags.NoPadding);
            // the steps
            string[] names = { L.T("Image"), Where == Place.Internal ? L.T("Disk") : L.T("Drive"), L.T("Install") };
            int y0 = 300, gap = 84;
            for (int i = 0; i < 3; ++i)
            {
                float cx = Ui.Sf(40), cy = Ui.Sf(y0 + i * gap + 14), d = Ui.Sf(26);
                if (i < 2)
                    using (var pen = new Pen(stepState[i] == 2 ? Color.FromArgb(120, 84, 200, 124) : Color.FromArgb(60, 255, 255, 255), Math.Max(1f, Ui.Sf(1.5f))))
                        g.DrawLine(pen, cx, cy + d / 2f + Ui.Sf(5), cx, cy + Ui.Sf(gap) - d / 2f - Ui.Sf(5));
                var box = new RectangleF(cx - d / 2f, cy - d / 2f, d, d);
                if (stepState[i] == 2)
                {
                    using (var b = new SolidBrush(Color.FromArgb(84, 200, 124))) g.FillEllipse(b, box);
                    using (var pen = new Pen(Ui.Ink, Math.Max(1.6f, Ui.Sf(2f))) { StartCap = System.Drawing.Drawing2D.LineCap.Round, EndCap = System.Drawing.Drawing2D.LineCap.Round, LineJoin = System.Drawing.Drawing2D.LineJoin.Round })
                        g.DrawLines(pen, new[] { new PointF(box.Left + d * 0.27f, box.Top + d * 0.53f), new PointF(box.Left + d * 0.44f, box.Top + d * 0.69f), new PointF(box.Left + d * 0.73f, box.Top + d * 0.33f) });
                }
                else
                {
                    if (stepState[i] == 1) using (var b = new SolidBrush(Ui.Silver)) g.FillEllipse(b, box);
                    else using (var pen = new Pen(Color.FromArgb(110, 255, 255, 255), Math.Max(1f, Ui.Sf(1.4f)))) g.DrawEllipse(pen, box);
                    TextRenderer.DrawText(g, (i + 1).ToString(), Ui.F(12.5f, "semi"), Rectangle.Round(box), stepState[i] == 1 ? Ui.Ink : soft,
                                          TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
                }
                Ui.Draw(g, names[i], Ui.F(15f, "semi"), new Rectangle(Ui.S(66), Ui.S(y0 + i * gap + 3), header.Width - Ui.S(82), Ui.S(24)),
                        stepState[i] == 0 ? soft : text, TextFormatFlags.NoPadding | TextFormatFlags.EndEllipsis);
                Ui.Draw(g, stepSub[i], Ui.F(12f), new Rectangle(Ui.S(66), Ui.S(y0 + i * gap + 26), header.Width - Ui.S(82), Ui.S(34)), soft,
                                      TextFormatFlags.WordBreak | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPadding);
            }
        }

        static float MeasureTracked(Graphics g, string s, Font f, float tracking)
        {
            float w = 0;
            using (var fmt = new StringFormat(StringFormat.GenericTypographic))
                foreach (char ch in s) w += g.MeasureString(ch.ToString(), f, 1000, fmt).Width + tracking * f.Size;
            return w - tracking * f.Size;
        }

        void DrawDisk(object sender, DrawItemEventArgs e)
        {
            if (e.Index < 0) return;
            var d = (DiskInfo)list.Items[e.Index];
            bool selected = (e.State & DrawItemState.Selected) != 0;
            Graphics g = e.Graphics;
            g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
            Rectangle r = e.Bounds;
            Color back = selected ? Ui.Pick : Ui.Back;
            Color main = selected ? Ui.PickText : Ui.Text;
            Color soft = selected ? Ui.Blend(Ui.PickText, Ui.Pick, 0.22f) : Ui.Soft;
            Color faint = selected ? Ui.Blend(Ui.PickText, Ui.Pick, 0.42f) : Ui.Faint;
            using (var b = new SolidBrush(back)) g.FillRectangle(b, r);
            if (selected)
                using (var b = new SolidBrush(Ui.FirstLight)) g.FillRectangle(b, r.Left, r.Top, Math.Max(3, Ui.S(4)), r.Height);
            else
                using (var pen = new Pen(Ui.Hair)) g.DrawLine(pen, r.Left + Ui.S(16), r.Bottom - 1, r.Right - Ui.S(16), r.Bottom - 1);
            // a small drawing of the drive: a USB stick, or a disk inside the PC
            float x = r.Left + Ui.Sf(20), y = r.Top + r.Height / 2f;
            using (var pen = new Pen(selected ? main : Ui.Faint, Math.Max(1.5f, Ui.Sf(2f))) { LineJoin = System.Drawing.Drawing2D.LineJoin.Round })
            {
                if (d.Removable)
                {
                    using (var p = Ui.Round(new RectangleF(x, y - Ui.Sf(9), Ui.Sf(26), Ui.Sf(18)), Ui.Sf(3))) g.DrawPath(pen, p);
                    g.DrawRectangle(pen, x + Ui.Sf(26), y - Ui.Sf(5), Ui.Sf(9), Ui.Sf(10));
                }
                else
                {
                    using (var p = Ui.Round(new RectangleF(x, y - Ui.Sf(12), Ui.Sf(34), Ui.Sf(24)), Ui.Sf(4))) g.DrawPath(pen, p);
                    g.DrawLine(pen, x + Ui.Sf(6), y + Ui.Sf(5), x + Ui.Sf(16), y + Ui.Sf(5));
                    using (var b = new SolidBrush(selected ? Ui.FirstLight : Ui.Faint)) g.FillEllipse(b, x + Ui.Sf(26), y + Ui.Sf(3), Ui.Sf(4), Ui.Sf(4));
                }
            }
            int tx = r.Left + Ui.S(72), tw = r.Width - Ui.S(72) - Ui.S(14);
            const TextFormatFlags flags = TextFormatFlags.Left | TextFormatFlags.NoPadding | TextFormatFlags.EndEllipsis | TextFormatFlags.SingleLine;
            Ui.Draw(g, d.Title, Ui.F(15f, "semi"), new Rectangle(tx, r.Top + Ui.S(8), tw, Ui.S(22)), main, flags);
            Ui.Draw(g, d.Detail, Ui.F(13f), new Rectangle(tx, r.Top + Ui.S(29), tw, Ui.S(18)), soft, flags);
            Ui.Draw(g, SerialLine(d), Ui.F(12f), new Rectangle(tx, r.Top + Ui.S(47), tw, Ui.S(16)), faint, flags);
            if ((e.State & DrawItemState.Focus) != 0 && selected)
                using (var pen = new Pen(Color.FromArgb(120, main)) { DashStyle = System.Drawing.Drawing2D.DashStyle.Dot })
                    g.DrawRectangle(pen, r.Left + 2, r.Top + 2, r.Width - 5, r.Height - 5);
        }

        // "Restart into LibreELEC Hades" next to a drive that has Hades: on a USB drive in its notice, which grows to hold it; on a disk
        // inside the PC under its options, where the partition to shrink would be. Off while a disk is worked on.
        void PlaceRestartRow(bool show, bool internalPlace)
        {
            restartRow.Visible = show;
            bool inNotice = show && !internalPlace;
            // (the notice keeps the room of the row under its text; where the row goes, and how tall the notice is: Flow)
            notice.Padding = new Padding(Ui.S(16), Ui.S(8), Ui.S(10), Ui.S(inNotice ? 8 + 46 : 8));
            if (!show) return;
            // (inside the notice, as a control of it: it is drawn over the notice, never under it)
            Control parent = inNotice ? (Control)notice : options;
            if (restartRow.Parent != parent) restartRow.Parent = parent;
            int width = inNotice ? 712 - 16 - 10 : 712;
            restartRow.BackColor = inNotice ? notice.BackColor : Ui.Back;
            R(restartButton, 0, 0, 262, 36);
            R(restartShortcut, 278, 6, width - 278, 24);
            restartButton.Enabled = !busy;
            SetShortcutBox(restartShortcut);
        }

        // Where the options, the boxes under them, the status and the buttons go, and how tall the window is. Each of them goes where
        // LayoutAll put it, or lower where what is above it is taller than it was laid out (a translation longer than the English
        // takes more lines: every text is read whole, in every language), with the same gap to it. A text meant for one line
        // that does not fit there takes the room on its side where there is some, and more lines where not. The boxes, the
        // status and the buttons stay at the foot of the window. The window grows only when it cannot hold it all, and then stays
        // that tall (windowHigh). With the texts of English, all of it is where LayoutAll put it.
        void Flow()
        {
            int T = Top0;
            var disk = list.SelectedItem as DiskInfo;
            bool internalPlace = Where == Place.Internal, has = disk != null && disk.HasHades;
            bool volumes = internalPlace && beside.Checked && disk != null && !has;

            // "Choose another..." as wide as its text, towards the left, with "Download..." under it; the name of the image gives up that room
            B(imageLabel, 24, T + 30, 564, 38);
            B(imageButton, 596, T - 2, 140, 32);
            B(download, 596, T + 36, 140, 22);
            int wide = Ui.ButtonWidth(imageButton);
            if (wide > imageButton.Width)
            {
                int right = imageButton.Right;
                imageButton.SetBounds(right - wide, imageButton.Top, wide, imageButton.Height);
                download.SetBounds(right - wide, download.Top, wide, download.Height);
                imageLabel.Width = Math.Min(imageLabel.Width, imageButton.Left - Ui.S(8) - imageLabel.Left);
            }

            // the options (unscaled, from their top); y: the foot of what is placed so far
            int y;
            if (internalPlace)
            {
                // the two ways side by side, each as wide as its text up to the next one or the edge, and on more lines past that
                R(beside, 2, 0, 330, 24);
                R(whole, 338, 0, 330, 24);
                beside.Width = Ui.Wider(beside.Width, Ui.ToggleWidth(beside), whole.Left - Ui.S(6) - beside.Left);
                whole.Width = Ui.Wider(whole.Width, Ui.ToggleWidth(whole), Ui.S(712) - whole.Left);
                int row = Math.Max(Ui.ToggleHeight(beside, 24), Ui.ToggleHeight(whole, 24));
                beside.Height = whole.Height = Ui.S(row);
                int top = Math.Max(28, row + 4);
                R(explain, 0, top, 712, 102);
                int tall = Ui.Grown(explain, 102, 2000);
                explain.Height = Ui.S(tall);
                y = top + tall;
                if (volumes)
                {
                    int at = Math.Max(138, y + 8);
                    R(volumeLabel, 0, at + 4, 176, 22);
                    R(volumeBox, 178, at, 250, 26);
                    R(sizeLabel, 446, at + 4, 132, 22);
                    R(sizeBox, 580, at + 1, 72, 26);
                    R(sizeUnit, 656, at + 4, 50, 22);
                    // "Space for Hades:" longer than its place goes further left, as far as the list of the partitions lets it,
                    // and on more lines past that (and with it the row)
                    int need = Ui.LabelWidth(sizeLabel);
                    if (need > sizeLabel.Width)
                    {
                        int left = Math.Max(volumeBox.Right + Ui.S(8), sizeLabel.Right - need);
                        sizeLabel.SetBounds(left, sizeLabel.Top, sizeLabel.Right - left, sizeLabel.Height);
                    }
                    int label = Math.Max(Ui.Grown(volumeLabel, 22, 2000), Ui.Grown(sizeLabel, 22, 2000));
                    volumeLabel.Height = sizeLabel.Height = Ui.S(label);
                    y = at + Math.Max(26, 4 + label);
                }
                if (has)
                {
                    int at = Math.Max(134, y + 4);
                    R(restartRow, 0, at, 712, 36);
                    y = at + 36;
                }
            }
            else
            {
                // the notice, as tall as its text, with the row of the restart under the text where the drive has Hades
                int tall = has ? 104 : 60;
                R(notice, 0, 0, 712, tall);
                tall = Ui.Grown(notice, tall, 2000);
                notice.Height = Ui.S(tall);
                if (has) R(restartRow, 16, tall - 46, 712 - 16 - 10, 36);
                y = tall;
            }
            if (internalPlace || has)
            {
                int at = Math.Max(172, y + (internalPlace && has ? 2 : 8));
                R(remove, 0, at, 400, 22);
                y = at + 22;
            }
            int panel = Math.Max(194, y);
            B(options, 24, T + 318, 712, panel);

            // The boxes, the status and the buttons: as laid out, foot = 138 above a margin of 32. A status that takes more lines
            // moves the buttons down into that margin, down to 20; past that the boxes go up, where the options leave room.
            // (the stages take the place of the options while a disk is worked on: then only they count)
            int content = busy && showSteps ? T + 320 + 150 : Math.Max(T + 318 + panel, T + 320 + 150);
            int secure = Ui.ToggleHeight(secureBox, 22), diagnose = Ui.ToggleHeight(diagnostics, 22), says = Ui.Grown(status, 22, 2000);
            int foot = secure + diagnose + 4 + 16 + 2 + says + 4 + 46, more = foot - 138;
            int margin = 32 - Math.Min(12, more);
            // Options that take more room move the boxes down the same way, into the margin down to 20; past that the window grows,
            // with the margin as laid out.
            int boxes = Math.Max(content, windowHigh - 170 - Math.Max(0, more - 12));
            if (boxes + foot + 20 > windowHigh) windowHigh = boxes + foot + margin;
            B(secureBox, 26, boxes, 710, secure);
            B(diagnostics, 26, boxes + secure, 710, diagnose);
            B(bar, 24, boxes + secure + diagnose + 4, 712, 16);
            B(status, 24, boxes + secure + diagnose + 22, 712, says);
            int buttons = boxes + secure + diagnose + 22 + says + 4;
            B(update, 24, buttons, 372, 46);
            B(go, has ? 404 : 24, buttons, has ? 332 : 712, 46);
            Stand();
        }

        // The window at its height (windowHigh), with what goes with it: the bar at the side and its links, and the panel of "done". A
        // window that grew past the foot of its display goes up.
        void Stand()
        {
            var size = new Size(Ui.S(X0 + 760), Ui.S(windowHigh));
            if (ClientSize != size) ClientSize = size;
            if (header.Height != Ui.S(windowHigh))
            {
                header.SetBounds(0, 0, Ui.S(216), Ui.S(windowHigh));
                header.Invalidate(); // (its colour runs from top to foot)
            }
            R(language, 24, windowHigh - 44, 168, 22);
            R(restart, 24, windowHigh - 92, 180, 42);
            donePanel.SetBounds(Ui.S(X0), 0, Ui.S(760), Ui.S(windowHigh));
            if (!Ui.FixedScale && IsHandleCreated && Visible)
            {
                Rectangle area = Screen.FromControl(this).WorkingArea;
                if (Bottom > area.Bottom) Top = Math.Max(area.Top, area.Bottom - Height);
            }
        }
    }
}
