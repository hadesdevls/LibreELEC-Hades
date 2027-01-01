// LibreELEC Hades installer for Windows: what starting with Secure Boot means, in plain words: what the person will see and do first, and
// what is changed in the PC behind a button, whole. It opens when the box is ticked, and, by itself, before Hades goes on a drive of a PC that
// has Secure Boot on and nobody has said anything of it: without that answer, the drive would not start there.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Windows.Forms;

namespace Hades.Installer
{
    sealed class SecureSheet : Sheet
    {
        readonly PillButton yes = new PillButton(), no = new PillButton();
        readonly string said, inside;

        // look: what is known of the PC. asks: before an installation, with the answer of going on without it (DialogResult.No); else No is
        // that the box stays as it was (Cancel)
        public SecureSheet(Enroll.Look look, bool asks) : base(asks ? L.T("This PC has Secure Boot turned on") : L.T("Start with Secure Boot"), 640)
        {
            look = look ?? new Enroll.Look();
            var intro = new Say();
            intro.Text = look.SecureBoot == 0
                ? L.T("Secure Boot is off on this PC now, and Hades starts without this option. Tick it only if you are going to turn Secure Boot on.")
                : L.T("With it, the PC starts only what it knows. Hades starts all the same: you accept its key once, and this program tells you how.");
            intro.ForeColor = Ui.Soft;
            var rows = new List<FactRow>();
            Action<string, string, string, bool> row = delegate(string sign, string name, string text, bool warm)
            {
                var r = new FactRow();
                r.Tell(sign, name, text, warm);
                rows.Add(r);
            };
            // (what stands in the way, first)
            if (look.ThirdPartyCa == 0)
                row("note", L.T("First, one setting of the BIOS"),
                    L.T("The firmware of this PC does not have the Microsoft certificate that Linux boot programs use (“Microsoft " +
                        "3rd Party UEFI CA”), so Hades will not start with Secure Boot on. In the BIOS look for “Allow Microsoft " +
                        "3rd Party UEFI CA” or similar, and turn it on."), true);
            row("tv", L.T("Once, in the first start"),
                L.T("The first time Hades starts, a blue screen appears (it is normal). Choose “Enroll MOK”, “Continue”, “Yes”, type " +
                    "the 4-digit code that this installer shows you when it is done, and choose “Reboot”. It is done once; after " +
                    "that Hades starts with no questions."), false);
            if (look.BitLocker == 1)
                row("shield", "BitLocker",
                    L.T("This PC uses BitLocker. Accepting the key does not ask for its recovery key, but changing Secure Boot in " +
                        "the BIOS can: have your recovery key at hand."), false);
            if (asks)
                row("usb", L.T("If the drive is for another PC"),
                    L.T("One that has Secure Boot off starts it without any of this: go on without it. On this PC, it would not start until you turn Secure Boot off in the BIOS."), false);
            else
                row("restart", L.T("Without this option"),
                    L.T("Without this option nothing changes: Hades starts as it always did, and Secure Boot has to be off in the BIOS."), false);
            inside = L.Paragraphs(
                L.T("The installer makes a key that belongs to this PC alone. It is kept in the Hades storage and nowhere else."),
                L.T("What it writes in the firmware of this PC when it finishes: a request of about 1 KB for the boot program of " +
                    "Hades (shim) to offer that key at the next start of Hades, and a short list with which Hades recognizes its " +
                    "drive when it starts (about 100 bytes for each drive). Nothing else: it does not change the Secure Boot lists " +
                    "of the PC (db, KEK, PK, dbx), the boot order or the start of Windows, and nothing of it stays running."),
                L.T("When it starts with Secure Boot, the boot program of Hades (it comes from Debian 13) updates, in the firmware, a " +
                    "list that blocks old Linux boot loaders with known faults (from before February 2025). If this PC has another " +
                    "Linux with Secure Boot that has not been updated since then, update it first. Windows is not affected."));
            var more = new RowButton();
            more.Text = L.T("What it changes in this PC");
            more.Detail = L.T("The key, what is written in the firmware, and other Linux systems");
            more.Click += delegate { Note.Show(this, more.Text, inside); };

            const int row66 = 66;
            int rest = Ui.S(row66 + 20 + 48 + 24), y = HeadFoot, words = 0;
            intro.Font = Font;
            intro.SetBounds(Ui.S(Edge), y, Ui.S(Inner), 10);
            intro.Height = Ui.TextHeight(intro) + 1;
            foreach (FactRow r in rows) { r.Width = Ui.S(Inner); words += r.Needed() + 14; }
            // (where the display is too low for all of it, the words scroll and the buttons stay)
            int all = intro.Height + Ui.S(18 + words), most = Most() - y - rest;
            Control on = this;
            int wide = Inner, left = Edge, at = y;
            if (all > most)
            {
                var box = new ScrollBox();
                box.BackColor = BackColor;
                box.SetBounds(Ui.S(Edge), y, Ui.S(Inner), Math.Max(Ui.S(160), most));
                box.AccessibleName = intro.Text;
                wide = Inner - (int)Math.Ceiling(SystemInformation.VerticalScrollBarWidth / Ui.Scale) - 8;
                left = at = 0;
                on = box;
                Controls.Add(box);
                y = box.Bottom;
            }
            on.Controls.Add(intro);
            Mirror.Put(intro, Ui.S(left), at, Ui.S(wide), 10);
            intro.Height = Ui.TextHeight(intro) + 1;
            at += intro.Height + Ui.S(18);
            foreach (FactRow r in rows)
            {
                on.Controls.Add(r);
                Mirror.Put(r, Ui.S(left), at, Ui.S(wide), 10);
                r.Height = Ui.S(r.Needed());
                at += r.Height + Ui.S(14);
            }
            if (on == this) y = at;
            Controls.Add(more);
            more.SetBounds(Ui.S(Edge), y, Ui.S(Inner), Ui.S(row66));
            y = more.Bottom + Ui.S(20);
            yes.Text = asks ? L.T("Start with Secure Boot") : L.T("Use Secure Boot");
            yes.DialogResult = DialogResult.OK;
            no.Text = asks ? L.T("Go on without it") : L.T("Cancel");
            no.DialogResult = asks ? DialogResult.No : DialogResult.Cancel;
            ClientSize = new Size(Ui.S(Wide), Buttons(yes, no, y, false));
            if (asks)
            {
                // (Escape and the cross: nothing is installed)
                KeyPreview = true;
                KeyDown += delegate(object s, KeyEventArgs e) { if (e.KeyCode == Keys.Escape) DialogResult = DialogResult.Cancel; };
                AcceptButton = yes;
                ActiveControl = yes;
            }
            else
            {
                AcceptButton = CancelButton = no;
                ActiveControl = no;
            }
            said = intro.Text;
            foreach (FactRow r in rows) said += "\r\n" + r.AccessibleName;
        }

        // (for the tests)
        public string Said { get { return said + "\r\n" + inside; } }
        public bool ActionReady { get { return yes.Enabled; } }
#if HADES_TESTS
        // the answer of a person: OK, No or Cancel
        public void Answer(DialogResult what)
        {
            if (what == DialogResult.OK) yes.PerformClick();
            else if (what == DialogResult.Cancel) DialogResult = what;
            else no.PerformClick();
        }
#endif
    }
}
