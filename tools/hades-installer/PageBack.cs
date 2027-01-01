// LibreELEC Hades installer for Windows: the page of "Go back to the previous version": which version the drive keeps, and the one button that asks
// Hades for it, or that takes back what was asked. What is written, and how, is in GoBack.cs.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Windows.Forms;

namespace Hades.Installer
{
    sealed class BackPage : ToolPage
    {
        const int Main = 610, Side = Whole - Main - 16;
        readonly DiskCard card = new DiskCard();
        readonly Box box = new Box();
        readonly FactRow what = new FactRow(), stays = new FactRow(), when = new FactRow(), dark = new FactRow();
        readonly Hero hero = new Hero();
        readonly PillButton act = new PillButton();
        GoBack found;           // null: it is being read, or it could not be (failed)
        bool failed, working, off, done; // (off: what was asked last is to take the note off; done: it was done in this page)
        Exception wrong;        // why it was not

        public BackPage(MainForm of) : base(of, true)
        {
            act.OnBlack = true;
            act.Click += delegate { Act(); };
            hero.Controls.Add(act);
            box.Controls.AddRange(new Control[] { what, stays, when, dark });
            Controls.AddRange(new Control[] { card, box, hero });
        }

        KeyCannotException Cannot { get { return wrong as KeyCannotException; } }
        bool Bent { get { return Cannot != null && Cannot.Way == KeyCannotException.Kind.Repair; } }
        bool Full { get { return Cannot != null && Cannot.Way == KeyCannotException.Kind.Update; } }
        bool None { get { return found != null && found.Before == null && !found.Waiting; } }

        public override bool Working { get { return working; } }

        public override void Words()
        {
            base.Words();
            Title.Text = L.T("Go back to the previous version");
            card.Shown = card.Shown ?? Of.ToolDrive;
            what.Tell("past", L.T("What changes"),
                      L.T("Only the system. When Hades updates itself, it keeps the version that was there, on the same drive, for as long as there is room to spare."), false);
            stays.Tell("ok", L.T("What stays as it is"),
                       L.T("Your settings, your add-ons, your accounts and your library. Hades makes a copy of them before it goes back."), false);
            when.Tell("restart", L.T("When it happens"),
                      L.T("The next time that Hades starts with this drive. It asks for a yes first, and its screen says how to give it: the power button of that PC is enough."), false);
            dark.Tell("tv", L.T("If the TV shows nothing"),
                      L.T("Hades goes back by itself after three starts in which the new version could not show anything. Turn the PC off and on, and give it a couple of minutes each time."), false);
            Say();
        }

        void Say()
        {
            bool reading = found == null && !failed;
            var lines = new List<HeroLine>();
            string title;
            act.Visible = !reading && !failed && !working;
            act.Outline = found != null && found.Waiting && wrong == null;
            act.Text = Bent ? L.T("Check and repair") : Full || None ? L.T("Install another version") : wrong != null ? L.T("Try again")
                     : found != null && found.Waiting ? L.T("Do not go back") : found != null ? L.F("Go back to {0}", found.Before) : "";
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
            else if (found.Waiting)
            {
                title = found.Before == null ? L.T("Request saved") : L.F("It goes back to {0}", found.Before);
                lines.Add(new HeroLine("restart", L.T("Start Hades with this drive: its screen asks for a yes, and it does the rest")));
                lines.Add(new HeroLine("ok", L.T("If you change your mind, cancel the request here, or leave the question on the screen unanswered")));
            }
            else if (None)
            {
                title = L.T("This drive only has the current version");
                lines.Add(new HeroLine("past", L.T("Since version 3.1, Hades keeps the previous one when it updates, if there is enough space")));
                lines.Add(new HeroLine("ok", L.T("Any other version can be put on it too, and your settings and add-ons stay: get it with “Download...”")));
            }
            else
            {
                title = L.F("{0} is still here", found.Before);
                if (found.Now != null) lines.Add(new HeroLine("disk", L.F("This drive has {0} now", found.Now)));
                lines.Add(new HeroLine("shield", done ? L.T("Request cancelled: Hades starts as always")
                                                       : L.T("One small note goes into the drive, and nothing else on it changes")));
            }
            hero.Tell(title, lines, !act.Visible ? 20 : 20 + 58 + 18);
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
            Action<GoBack> show = delegate(GoBack b)
            {
                found = b;
                failed = b == null;
                Say();
                Again();
                if (act.Visible) act.Focus();
            };
            if (MainForm.Test != null) { if (MainForm.Test.Back != null) show(MainForm.Test.Back); }
            else Read(delegate { return GoBack.Of(d); }, show);
        }

        void Forget()
        {
            found = null;
            wrong = null;
            working = off = done = false;
        }

        public override void Gone()
        {
            base.Gone();
            Forget();
        }

        void Act()
        {
            if (Bent) Of.Go(Page.Check);
            else if (Full || None) Of.Repair(card.Shown);
            else Do(wrong != null ? !off : !found.Waiting, false);
        }

        // put: the note goes in; else it goes away. take: as in KeyPage
        void Do(bool put, bool take)
        {
            DiskInfo d = card.Shown;
            working = true;
            wrong = null;
            off = !put;
            Say();
            Again();
            Read(delegate(Func<bool> stop)
            {
                try
                {
                    if (MainForm.Test == null) GoBack.Do(d, put, take);
                    else if (MainForm.Test.BackWork != null) MainForm.Test.BackWork(put, take);
                    return null;
                }
                catch (Exception e) { Log.Line("go back: " + e); return e; }
            }, delegate(Exception why)
            {
                working = false;
                if (why is PartitionInUseException && !take)
                {
                    bool wsl = MainForm.Test == null && Wsl.Running, yes;
                    using (ConfirmForm ask = MainForm.AskTakeForCode(d, wsl)) yes = ask.ShowDialog(FindForm()) == DialogResult.OK;
                    Log.Line("the partition is in use (WSL running: " + wsl + "): the user " + (yes ? "has it taken" : "leaves it as it is"));
                    if (yes) { Do(put, true); return; }
                }
                wrong = why;
                if (why == null)
                {
                    done = true;
                    found.Waiting = put;
                }
                Say();
                Again();
                act.Focus();
            });
        }

        public override Control First { get { return act.Visible ? act : (Control)Back; } }

        public override int Arrange(int high)
        {
            int y = Head(Main) + 14;
            MainForm.R(card, 0, y, Main, DriveList.Card);
            y += DriveList.Card + 12;
            box.BackColor = Ui.Surface;
            int at = 18;
            foreach (FactRow r in new[] { what, stays, when, dark })
            {
                MainForm.R(r, 20, at, Main - 40, 10);
                int h = Math.Max(46, r.Needed());
                MainForm.R(r, 20, at, Main - 40, h);
                at += h + 12;
            }
            int need = y + at + 6;
            hero.BackColor = Ui.Hero;
            Hero.Dress(act);
            act.Font = Ui.F(18f, "medium");
            MainForm.R(hero, Main + 16, 0, Side, high);
            need = Math.Max(need, (int)Math.Ceiling(hero.WordsHeight(null) / Ui.Scale) + hero.Foot + (int)(hero.DiscY + hero.DiscRadius) + 24);
            int tall = Math.Max(need, high);
            MainForm.R(box, 0, y, Main, tall - y);
            MainForm.R(hero, Main + 16, 0, Side, tall);
            MainForm.R(act, 20, tall - 20 - 58, Side - 40, 58);
            return need;
        }
    }
}
