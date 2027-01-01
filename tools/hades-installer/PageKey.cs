// LibreELEC Hades installer for Windows: the page for a TV that shows nothing: a code for one phone, which goes into the drive and on the screen,
// and what to do with it, step by step. What is written, and how, is in PhoneKey.cs; the drawing of the code, in Qr.cs.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Text;
using System.Windows.Forms;

namespace Hades.Installer
{
    sealed class KeyPage : ToolPage
    {
        const int Main = 610, Side = Whole - Main - 16, Paper = 452;
        readonly DiskCard card = new DiskCard();
        readonly Box box = new Box(), paper = new Box(), steps = new Box();
        readonly FactRow can = new FactRow(), cannot = new FactRow(), lasts = new FactRow(), needs = new FactRow();
        readonly Hero hero = new Hero();
        readonly PillButton act = new PillButton(), other = new PillButton(), copy = new PillButton();
        readonly QrView code = new QrView();
        readonly TextBox address = new TextBox();
        readonly StepRow[] rows = { new StepRow(), new StepRow(), new StepRow(), new StepRow() };
        KeyDrive found;         // null: it is being read, or it could not be (failed)
        bool failed, working, gone, off; // (off: what was asked last is to take the code off)
        string letters;         // of the code that was made; null: none is on show. They go when the page does
        Exception wrong;        // why the last one was not made, or not taken off

        public KeyPage(MainForm of) : base(of, true)
        {
            act.OnBlack = other.OnBlack = true;
            other.Outline = true;
            act.Click += delegate { Act(); };
            other.Click += delegate { Do(null, false); };
            hero.Controls.AddRange(new Control[] { act, other });
            box.Controls.AddRange(new Control[] { can, cannot, lasts, needs });
            address.ReadOnly = address.Multiline = true;
            address.BorderStyle = BorderStyle.None;
            address.TextAlign = HorizontalAlignment.Center;
            address.RightToLeft = RightToLeft.No;
            // (what is in the box is copied by the box, as Ctrl+C does, and only when this is pressed)
            copy.Click += delegate
            {
                address.SelectAll();
                address.Copy();
                copy.Text = L.T("Copied");
            };
            paper.Controls.AddRange(new Control[] { code, address, copy });
            steps.Controls.AddRange(rows);
            Controls.AddRange(new Control[] { card, box, hero, paper, steps });
        }

        bool Made { get { return letters != null; } }
        KeyCannotException Cannot { get { return wrong as KeyCannotException; } }
        bool Older { get { return Cannot != null ? Cannot.Way == KeyCannotException.Kind.Update : found != null && !found.Knows; } }
        bool Bent { get { return Cannot != null && Cannot.Way == KeyCannotException.Kind.Repair; } }

        // (a window that is closed, or a page that is left, waits for the write)
        public override bool Working { get { return working; } }

        public override void Words()
        {
            base.Words();
            card.Shown = card.Shown ?? Of.ToolDrive;
            can.Tell("phone", L.T("What your phone will do"),
                     L.T("It says what is happening with the picture, asks Hades for the safe one (1080p, which any TV shows) and saves a report."), false);
            cannot.Tell("shield", L.T("What it will not do"),
                        L.T("It is no remote control, and it does not reach your settings, your accounts, your films or your files."), false);
            lasts.Tell("clock", L.T("How long it lasts"),
                       L.T("It is for one phone, the first that opens it, and for 24 hours of that PC being on. When the TV shows something again, Hades says which phone came in and asks whether you want to leave it."), false);
            needs.Tell("wifi", L.T("What you need"),
                       L.T("The phone and the PC of Hades on your home network. If Hades has never been on your Wi-Fi, connect a network cable to that PC."), false);
            code.AccessibleName = L.T("The code for your phone");
            address.AccessibleName = L.T("The address that the code has");
            copy.Text = L.T("Copy the address");
            Say();
        }

        void Say()
        {
            Title.Text = Made ? L.T("Read this code with your phone") : L.T("The TV shows nothing");
            if (Made) SaySteps();
            bool reading = found == null && !failed;
            var lines = new List<HeroLine>();
            string title;
            act.Visible = !reading && !failed && !working && !Made;
            other.Visible = act.Visible && found.Waiting && wrong == null;
            act.Outline = gone;
            act.Text = Older ? L.T("Update") : Bent ? L.T("Check and repair") : wrong != null ? L.T("Try again")
                     : found != null && found.Waiting ? L.T("Make another code") : L.T("Make the code");
            other.Text = L.T("Remove the code");
            if (reading) title = L.T("Looking at the drive...");
            else if (failed)
            {
                title = L.T("The drive could not be read");
                lines.Add(new HeroLine("usb", L.T("Connect it again, or to another port, and come back to this page.")));
            }
            else if (working) title = L.T("Writing on the drive...");
            else if (wrong != null)
            {
                title = L.T("It was not completed.").TrimEnd('.', '。');
                lines.Add(new HeroLine("note", Trouble.Said(wrong), true));
                if (wrong is IOException) lines.Add(new HeroLine("usb", L.T("Your settings were not touched. Try again, or in another port.")));
            }
            else if (Older)
            {
                title = L.T("Update this Hades first");
                lines.Add(new HeroLine("tv", KeyCannotException.Old().Message));
                lines.Add(new HeroLine("ok", L.T("Your settings and your add-ons stay as they are")));
            }
            else if (found.Waiting)
            {
                title = L.T("This drive has a code already");
                lines.Add(new HeroLine("pulse", L.T("Nobody has used it: Hades takes it the next time that it starts")));
                lines.Add(new HeroLine("phone", L.T("If your phone does not have it, make another one: the one that is there stops working")));
            }
            else if (gone)
            {
                title = L.T("The code was removed");
                lines.Add(new HeroLine("ok", L.T("Hades starts as always")));
            }
            else
            {
                title = L.T("See it from your phone");
                lines.Add(new HeroLine("phone", L.T("You read a code with its camera, and it opens a page of Hades")));
                lines.Add(new HeroLine("file", L.T("One small file goes into the drive, and nothing else on it changes")));
            }
            hero.Tell(title, lines, !act.Visible ? 20 : 20 + 58 + 18 + (other.Visible ? 48 + 10 : 0));
        }

        void SaySteps()
        {
            DiskInfo d = card.Shown;
            bool usb = d != null && d.Removable;
            string host = found.Host + ".local", wait = found.FirstStart
                ? L.T("The first time, Hades prepares its space and restarts by itself: wait five minutes, even if the TV shows nothing.")
                : L.T("Wait two minutes, even if the TV shows nothing.");
            string[] said =
            {
                L.T("Read the code with the camera"), L.T("The page that opens does not load yet, because Hades is not on. Leave it open in the phone."),
                usb ? L.T("Start Hades with this drive") : L.T("Restart this PC into Hades"),
                usb ? L.Sentences(L.T("If it goes in another PC, take it there."), wait) : wait,
                L.T("Load the page again in the phone"), L.T("It says what is happening, and it has the button for the safe picture."),
                L.T("If the phone does not find the page"),
                L.F("The phone has to be on the network of that PC, your home one and not one for guests. If it is, look for the address of the PC in the page of your router, and put it in the place of {0}.", host)
            };
            for (int i = 0; i < rows.Length; ++i)
            {
                rows[i].Number = i + 1;
                rows[i].Title = said[2 * i];
                rows[i].Body = said[2 * i + 1];
                rows[i].Last = i + 1 == rows.Length;
                rows[i].AccessibleName = said[2 * i] + ". " + said[2 * i + 1];
                rows[i].Invalidate();
            }
            string to = PhoneKey.Address(found.Host, letters);
            if (address.Text == to) return;
            address.Text = to;
            code.Code = Qr.Of(Encoding.ASCII.GetBytes(to));
        }

        public override void Shown()
        {
            DiskInfo d = Of.ToolDrive;
            card.Shown = d;
            Forget();
            failed = d == null;
            Say();
            Again();
            if (failed) return;
            Action<KeyDrive> show = delegate(KeyDrive k)
            {
                found = k;
                failed = k == null;
                Say();
                Again();
                if (act.Visible) act.Focus();
            };
            if (MainForm.Test != null) { if (MainForm.Test.Key != null) show(MainForm.Test.Key); }
            else Read(delegate { return KeyDrive.Of(d); }, show);
        }

        void Forget()
        {
            found = null;
            letters = null;
            wrong = null;
            working = gone = false;
            address.Text = "";
            code.Code = null;
            copy.Text = L.T("Copy the address");
        }

        // (the letters do not stay behind)
        public override void Gone()
        {
            base.Gone();
            Forget();
        }

        void Act()
        {
            if (Older) Of.Repair(card.Shown);
            else if (Bent) Of.Go(Page.Check);
            else if (wrong != null && off) Do(null, false);
            else Do(MainForm.Test != null ? MainForm.Test.KeyLetters : PhoneKey.Make(), false);
        }

        // made: the code that goes in; null: the one that is there goes away
        void Do(string made, bool take)
        {
            DiskInfo d = card.Shown;
            working = true;
            wrong = null;
            off = made == null;
            Say();
            Again();
            Read(delegate(Func<bool> stop)
            {
                try
                {
                    if (MainForm.Test == null) KeyJob.Do(d, made, take);
                    else if (MainForm.Test.KeyWork != null) MainForm.Test.KeyWork(made, take);
                    return null;
                }
                catch (Exception e) { Log.Line("phone key: " + e); return e; }
            }, delegate(Exception why)
            {
                working = false;
                if (why is PartitionInUseException && !take)
                {
                    bool wsl = MainForm.Test == null && Wsl.Running, yes;
                    using (ConfirmForm ask = MainForm.AskTakeForCode(d, wsl)) yes = ask.ShowDialog(FindForm()) == DialogResult.OK;
                    Log.Line("the partition is in use (WSL running: " + wsl + "): the user " + (yes ? "has it taken" : "leaves it as it is"));
                    if (yes) { Do(made, true); return; }
                }
                wrong = why;
                if (why == null)
                {
                    letters = made;
                    gone = made == null;
                    found.Waiting = made != null;
                }
                Say();
                Again();
                if (Made) copy.Focus(); else act.Focus();
            });
        }

        public override Control First { get { return act.Visible ? act : (Control)Back; } }

        public override int Arrange(int high)
        {
            int y = Head(Made ? Whole : Main) + 14;
            card.Visible = box.Visible = hero.Visible = !Made;
            paper.Visible = steps.Visible = Made;
            if (Made) return Steps(y, high);
            MainForm.R(card, 0, y, Main, DriveList.Card);
            y += DriveList.Card + 12;
            box.BackColor = Ui.Surface;
            int at = 18;
            foreach (FactRow r in new[] { can, cannot, lasts, needs })
            {
                MainForm.R(r, 20, at, Main - 40, 10);
                int h = Math.Max(46, r.Needed());
                MainForm.R(r, 20, at, Main - 40, h);
                at += h + 12;
            }
            int need = y + at + 6;
            hero.BackColor = Ui.Hero;
            Hero.Dress(act, other);
            act.Font = Ui.F(18f, "medium");
            other.Font = Ui.F(16f, "medium");
            MainForm.R(hero, Main + 16, 0, Side, high);
            need = Math.Max(need, (int)Math.Ceiling(hero.WordsHeight(null) / Ui.Scale) + hero.Foot + (int)(hero.DiscY + hero.DiscRadius) + 24);
            int tall = Math.Max(need, high), foot = tall - 20;
            MainForm.R(box, 0, y, Main, tall - y);
            MainForm.R(hero, Main + 16, 0, Side, tall);
            if (other.Visible)
            {
                MainForm.R(other, 20, foot - 48, Side - 40, 48);
                foot -= 48 + 10;
            }
            MainForm.R(act, 20, foot - 58, Side - 40, 58);
            return need;
        }

        // The code at the left, black on white in any colours, with its address under it, and what to do at the right
        int Steps(int y, int high)
        {
            const int side = Paper - 2 * 16, wide = Whole - Paper - 16;
            paper.BackColor = address.BackColor = Color.White;
            address.ForeColor = copy.BackColor = Color.FromArgb(11, 11, 13);
            copy.ForeColor = Color.White;
            copy.Font = Ui.F(16f, "medium");
            // (a typeface that tells l from I and O from 0, for whoever has to type it, as large as one line of it takes: where a line ends in the
            // middle of the code, a "-" there would look like one that is not of the code. With a long name of the system it takes two)
            for (int size = 16; size >= 12; --size)
            {
                address.Font = Ui.Letters(size);
                if (address.Text.Length * TextRenderer.MeasureText("0", address.Font, Size.Empty, TextFormatFlags.NoPadding).Width + Ui.S(10) <= Ui.S(side)) break;
            }
            MainForm.R(address, 16, 0, side, 100);
            int tall = (int)Math.Ceiling((address.GetLineFromCharIndex(address.TextLength) + 1) * address.Font.Height / Ui.Scale) + 4, at = 16 + side + 6 + tall + 14 + 46 + 18;
            steps.BackColor = Ui.Surface;
            int next = 20;
            foreach (StepRow r in rows)
            {
                MainForm.R(r, 20, next, wide - 40, 10);
                int h = Math.Max(38, (int)Math.Ceiling(r.Tall / Ui.Scale)) + (r.Last ? 0 : 16);
                MainForm.R(r, 20, next, wide - 40, h);
                next += h + 16;
            }
            int need = y + Math.Max(at, next + 4), room = Math.Max(need, high) - y;
            // (the code in the middle of what its card is high)
            int top = 16 + Math.Max(0, (room - at) / 2);
            MainForm.R(code, 16, top, side, side);
            MainForm.R(address, 16, top + side + 6, side, tall);
            MainForm.R(copy, 16, top + side + 6 + tall + 14, side, 46);
            MainForm.R(paper, 0, y, Paper, room);
            MainForm.R(steps, Paper + 16, y, wide, room);
            return need;
        }
    }
}
