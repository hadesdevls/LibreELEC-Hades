// LibreELEC Hades installer for Windows: the window (MainForm), the panel at the end.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Text;
using System.Windows.Forms;

namespace Hades.Installer
{
    // The panel at the end: what to do now
    sealed partial class MainForm
    {
        // What the last panel says: that it is done, how to start it, and what the entries of the start menu of Hades do.
        // It is made again when the language or the scale changes.
        void BuildDone()
        {
            DiskInfo disk = doneDisk;
            if (disk == null) return;
            Place place = donePlace;
            bool updated = doneUpdated;
            string name = disk.ShownName;
            for (int i = donePanel.Controls.Count - 1; i >= 0; --i)
            {
                Control c = donePanel.Controls[i];
                if (c == close || c == doneRestart || c == doneShortcut) continue;
                donePanel.Controls.RemoveAt(i);
                c.Dispose();
            }
            int W = 696, x = 32, y = 24;
            Func<string, float, string, Color, Label> text = delegate(string t, float size, string kind, Color color)
            {
                var l = new Label();
                l.Text = t;
                l.Font = Ui.F(size, kind);
                l.ForeColor = color;
                l.BackColor = Ui.Back;
                donePanel.Controls.Add(l);
                return l;
            };
            // the check, and what is done
            var badge = new Panel();
            badge.BackColor = Ui.Back;
            R(badge, x, y, 48, 48);
            badge.Paint += delegate(object s, PaintEventArgs e)
            {
                e.Graphics.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
                float d = Ui.Sf(46);
                using (var b = new SolidBrush(Ui.Ok)) e.Graphics.FillEllipse(b, 1, 1, d, d);
                using (var pen = new Pen(Color.White, Math.Max(2f, Ui.Sf(3.2f))) { StartCap = System.Drawing.Drawing2D.LineCap.Round, EndCap = System.Drawing.Drawing2D.LineCap.Round, LineJoin = System.Drawing.Drawing2D.LineJoin.Round })
                    e.Graphics.DrawLines(pen, new[] { new PointF(1 + d * 0.27f, 1 + d * 0.53f), new PointF(1 + d * 0.43f, 1 + d * 0.68f), new PointF(1 + d * 0.74f, 1 + d * 0.34f) });
            };
            donePanel.Controls.Add(badge);
            Label head = text(updated ? L.T("LibreELEC Hades is updated")
                                      : L.T("LibreELEC Hades is installed"), 21f, "semi", Ui.Text);
            R(head, x + 64, y - 2, W - 64 - 140, 30);
            Label sub = text(updated ? L.F("On {0}, with your settings as they were. Checked by reading back what was written.", name)
                                     : L.F("On {0}. Checked by reading back what was written.", name),
                             13f, "", Ui.Soft);
            R(sub, x + 64, y + 30, W - 64 - 140, 40);
            y += 76;
            string diag = updated && doneDiag != null ? doneDiag.Text() : "";
            // (and what became of the choices of the old boot menus: BootMenus)
            string boot = updated && doneDiag != null && doneDiag.Boot != null ? doneDiag.Boot.Text() : "";
            if (boot.Length > 0) diag = L.Sentences(boot, diag);
            if (diag.Length > 0)
            {
                Label d = text(diag, 12.5f, "", Ui.Soft);
                int h = TextRenderer.MeasureText(diag, d.Font, new Size(Ui.S(W), 0), TextFormatFlags.WordBreak).Height;
                d.SetBounds(Ui.S(x), Ui.S(y), Ui.S(W), h + Ui.S(2));
                y += (int)Math.Ceiling(h / Ui.Scale) + 8;
            }

            // Secure Boot: the code of the blue screen of the first start, and the steps
            if (doneSecure != null && doneSecure.Enabled)
            {
                y += 6;
                bool coded = doneSecure.Code != null, kept = doneSecure.KeyKept;
                Label sbHead = text(kept ? L.T("Secure Boot: nothing to accept again")
                                         : coded ? L.T("Secure Boot: one step the first time")
                                                 : L.T("Secure Boot: accept the key on the first start"),
                                    15f, "semi", Ui.Text);
                R(sbHead, x, y, W, 24);
                y += 30;
                string how3 = kept
                    ? L.T("This Hades keeps its key: GRUB and the kernel were signed again with it, and the PC already accepts it.")
                    : coded
                    ? L.T("The first time Hades starts, a blue screen appears. Choose “Enroll MOK”, “Continue”, “Yes”, type this code and choose " +
                          "“Reboot”. It is asked only once. Keep the code until then.")
                    : L.T("This PC did not take the request that makes the blue screen offer the key by itself. On the first start choose " +
                          "“Enroll key from disk”, the disk of Hades, the file HADES-SB.CER, then “Continue”, “Yes” and “Reboot”. No code is asked for.");
                if (coded)
                {
                    Label code = text(string.Join(" ", System.Linq.Enumerable.Select(doneSecure.Code.ToCharArray(), c => c.ToString())),
                                      30f, "semi", Ui.Text);
                    code.BackColor = Ui.Surface;
                    code.TextAlign = ContentAlignment.MiddleCenter;
                    R(code, x, y, 168, 56);
                    Label steps = text(how3, 12.5f, "", Ui.Soft);
                    R(steps, x + 184, y - 2, W - 184, 62);
                    y += 62;
                }
                else
                {
                    Label steps = text(how3, 12.5f, "", Ui.Soft);
                    int h = TextRenderer.MeasureText(how3, steps.Font, new Size(Ui.S(W), 0), TextFormatFlags.WordBreak).Height;
                    steps.SetBounds(Ui.S(x), Ui.S(y), Ui.S(W), h + Ui.S(2));
                    y += (int)Math.Ceiling(h / Ui.Scale) + 6;
                }
                // the secret of the drive could not be written, and this PC lists other drives: the first start asks (DriveSecret.Result)
                if (doneSecure.Drive != null && doneSecure.Drive.WillAsk)
                {
                    string asks = L.T("The first time Hades starts with Secure Boot, it may ask whether this drive is yours. If it is, press Enter " +
                                      "(or the power button once).");
                    Label ask = text(asks, 12.5f, "", Ui.Soft);
                    int h = TextRenderer.MeasureText(asks, ask.Font, new Size(Ui.S(W), 0), TextFormatFlags.WordBreak).Height;
                    ask.SetBounds(Ui.S(x), Ui.S(y), Ui.S(W), h + Ui.S(2));
                    y += (int)Math.Ceiling(h / Ui.Scale) + 6;
                }
            }

            // how to start it
            y += 8;
            Label how = text(L.T("How to start it"), 15f, "semi", Ui.Text);
            R(how, x, y, W, 24);
            y += 32;
            // ... from here, with the box for a shortcut on the desktop (FirmwareBoot); and by hand, the cards
            R(doneRestart, x, y, 262, 36);
            R(doneShortcut, x + 278, y + 6, W - 278, 24);
            SetShortcutBox(doneShortcut);
            y += 36 + 12;
            int cw = (W - 24) / 3;
            string[] titles =
            {
                L.T("Restart the PC"),
                L.T("Open the boot menu"),
                place == Place.Usb ? L.T("Choose the USB drive") : L.T("Choose the disk")
            };
            string[] bodies =
            {
                place == Place.Usb ? L.T("Leave the drive plugged in.") : L.T("Nothing else to do first."),
                L.T("As soon as it turns on, press the key of the boot menu several times."),
                place == Place.Usb ? L.T("The entry that says UEFI.")
                                   : L.F("{0}, not \"Windows Boot Manager\".", name)
            };
            // (a title or a text that a translation makes longer makes its card taller, and the three stay as tall as each other)
            var cards = new StepCard[3];
            int cardHigh = 116;
            for (int i = 0; i < 3; ++i)
            {
                var card = new StepCard();
                card.Number = i + 1;
                card.Title = titles[i];
                card.Body = bodies[i];
                R(card, x + i * (cw + 12), y, cw, 116);
                donePanel.Controls.Add(card);
                cards[i] = card;
                cardHigh = card.Needed(cardHigh);
            }
            foreach (StepCard card in cards) card.Height = Ui.S(cardHigh);
            y += cardHigh + 10;
            var chips = new Chips();
            chips.Items = new[] { "ASUS  F8", "MSI  F11", "Gigabyte  F12", "ASRock  F11", L.T("Laptops  F12 / Esc") };
            chips.BackColor = Ui.Back;
            R(chips, x, y, W, 32);
            int chipH;
            using (Graphics g = chips.CreateGraphics()) chipH = chips.Flow(g, null);
            chips.Height = chipH;
            donePanel.Controls.Add(chips);
            y += (int)Math.Ceiling(chipH / Ui.Scale) + 12;
            if (!updated)
            {
                var first = new Callout();
                // (an image with hades-bootnext restarts into itself on UEFI; an older one, or a start by BIOS, goes by the boot order)
                first.Text = L.T("The first time, Hades prepares its space and restarts by itself; if Windows starts, choose Hades again.");
                first.Font = Ui.F(13f);
                first.ForeColor = Ui.Dark ? Ui.Text : Color.FromArgb(70, 50, 10);
                first.BackColor = Ui.CalloutBack;
                first.Bar = Ui.CalloutBar;
                first.Padding = new Padding(Ui.S(16), Ui.S(5), Ui.S(8), Ui.S(4));
                first.TextAlign = ContentAlignment.MiddleLeft;
                R(first, x, y, W, 30);
                // (a translation longer than the English goes on to more lines, and everything under it goes down)
                int high = Ui.Grown(first, 30, 120);
                first.Height = Ui.S(high);
                donePanel.Controls.Add(first);
                y += high + 14;
            }

            // what the entries of its menu do (the words of the menu itself; as the image says it)
            Label menu = text(L.T("What each entry of the Hades menu does"), 15f, "semi", Ui.Text);
            R(menu, x, y, W, 24);
            y += 30;
            bool hides = plan != null && plan.HidesOtherDisks;
            var rows = new List<string[]>();
            rows.Add(new[] { L.T("Run (recommended)"),
                             hides ? L.T("The normal start. The other NVMe and SATA disks stay hidden.")
                                   : L.T("The normal start.") });
            if (hides)
                rows.Add(new[] { L.T("Run (internal disks read-only)"),
                                 L.T("Like Run, and shows the internal disks, mounted read-only.") });
            rows.Add(new[] { "Live", L.T("Settings and add-ons stay in memory only, gone at power off.") });
            rows.Add(new[] { "Installer", L.T("Installs Hades on a disk you choose, erasing it. Asks twice first.") });
            foreach (string[] row in rows)
            {
                Label a = text(row[0], 13f, "semi", Ui.Text);
                R(a, x + 8, y, 230, 22);
                Label b = text(row[1], 13f, "", Ui.Soft);
                R(b, x + 244, y, W - 244, 22);
                // (as the callout above: a longer translation makes the row taller)
                int high = Math.Max(Ui.Grown(a, 22, 88), Ui.Grown(b, 22, 88));
                a.Height = b.Height = Ui.S(high);
                y += high + 4;
            }
            y += 10;

            // the rest
            var sb = new StringBuilder();
            sb.AppendLine(L.T("To go back to Windows, shut Hades down and turn the PC on without pressing anything."));
            if (Pc.SecureBoot == 1 && !(doneSecure != null && doneSecure.Enabled))
                sb.AppendLine(L.T("Secure Boot is turned on in this PC: Hades will not start until it is turned off in the BIOS. Turn it back on whenever you want to play something that requires it."));
            if (place == Place.Usb)
                sb.Append(L.T("If Windows says that a drive has to be formatted, press Cancel: it is the part of Hades, which Windows cannot read."));
            else
            {
                sb.AppendLine(L.T("To remove it: open this program, choose \"internal disk\", the disk, and \"Remove LibreELEC Hades\"."));
                sb.Append(L.T("If you ever reinstall Windows, unplug this disk first, or Windows may put its own startup files on it."));
            }
            Label notes = text(sb.ToString().TrimEnd(), 12.5f, "", Ui.Soft);
            R(notes, x, y, W, 100);
            int noteHigh = Ui.Grown(notes, 1, 2000); // (the height of its text)
            notes.Height = Ui.S(Math.Max(100, noteHigh));
            R(close, 598, 30, 130, 38);
            close.BringToFront();
            // (the window grows where a translation makes all of this taller than the window: Stand)
            windowHigh = Math.Max(windowHigh, y + noteHigh + 16);
            Stand();
        }

        // diag: what became of the folder hades-diag in an update
        public void ShowDone(DiskInfo disk, Place place, bool updated, DiagKeep diag = null, SbJob secure = null)
        {
            doneSecure = secure;
            doneDisk = disk;
            donePlace = place;
            doneUpdated = updated;
            doneDiag = diag;
            done = true;
            foreach (Control c in Controls)
                if (c != donePanel && c != header && c.Top >= donePanel.Top)
                {
                    if (c.Visible) doneHid.Add(c);
                    c.Visible = false;
                }
            language.LinkColor = language.VisitedLinkColor = Ui.InkSoft;
            donePanel.Visible = true;
            BuildDone();
            donePanel.BringToFront();
            // the steps of the bar at the side: all done (UpdateState is not called: it would put back what is hidden)
            stepState[0] = stepState[1] = stepState[2] = 2;
            stepSub[2] = L.T("Done");
            one.SetState(2);
            two.SetState(2);
            header.Invalidate();
        }

        // The panel of "done" goes: what it hid comes back, and what was skipped while it was on show is done now (the list of
        // disks again where a device came or went, else the state of what is chosen). Nothing in this window takes the panel
        // away yet (its button closes the window); this is the one way to do it.
        public void HideDone()
        {
            if (!done) return;
            done = false;
            donePanel.Visible = false;
            foreach (Control c in doneHid) c.Visible = true;
            doneHid.Clear();
            bool devices = doneSkippedDevices;
            doneSkippedDevices = doneSkippedState = false;
            if (devices) LoadDisks();
            else UpdateState();
            list.Invalidate();
        }

        // whether something waits for the panel to go (HideDone does it)
        public bool DoneWaits { get { return doneSkippedDevices || doneSkippedState; } }
    }
}
