// LibreELEC Hades installer for Windows: the page that moves LibreELEC Hades, with everything it has, to another disk. What can move and
// where to, and what is written, is decided in MoveWork.cs and Move.cs.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.Windows.Forms;

namespace Hades.Installer
{
    sealed class MovePage : ToolPage
    {
        const int Main = 610, Side = Whole - Main - 16;
        readonly DiskCard card = new DiskCard();
        readonly Box box = new Box();
        readonly FactRow what = new FactRow(), stays = new FactRow();
        readonly Say where = new Say(), none = new Say();
        readonly DriveList list = new DriveList();
        readonly LinkLabel missing = new LinkLabel();
        readonly Hero hero = new Hero();
        readonly PillButton move = new PillButton();
        Mover.Offer found;  // null: it is being read, or it could not be (failed)
        bool failed;

        public MovePage(MainForm of) : base(of, true)
        {
            move.OnBlack = true;
            move.Click += delegate { Of.MoveTo(card.Shown, Chosen, found); };
            hero.Controls.Add(move);
            list.SelectedIndexChanged += delegate { Say(); Again(); };
            missing.LinkClicked += delegate { Others(); };
            box.Controls.AddRange(new Control[] { what, stays, where, list, none, missing });
            Controls.AddRange(new Control[] { card, box, hero });
        }

        DiskInfo Chosen { get { return list.SelectedItem as DiskInfo; } }
        bool Ready { get { return found != null && found.Refused == null; } }

#if HADES_TESTS
        public bool Choose(DiskInfo disk)
        {
            for (int i = 0; i < list.Items.Count; ++i) if (((DiskInfo)list.Items[i]).SameAs(disk)) { list.SelectedIndex = i; return true; }
            return false;
        }
#endif

        public override void Words()
        {
            base.Words();
            Title.Text = L.T("Move to another disk");
            where.Text = list.AccessibleName = L.T("The disk it goes to");
            missing.Text = L.T("Don't see your disk?");
            card.Shown = card.Shown ?? Of.ToolDrive;
            Say();
        }

        void Say()
        {
            string goes = Ready && found.Films > 0 ? L.T("Hades with your settings, your add-ons and their accounts, your library, and what your space for films has.")
                                                   : L.T("Hades with your settings, your add-ons and their accounts, and your library.");
            what.Tell("move", L.T("What goes"), Ready ? L.Sentences(goes, L.F("About {0}.", Installer.Words.Size(found.Taken)),
                                                                          found.Shares ? L.T("What else is on that disk stays there.") : "") : goes, false);
            stays.Tell("shield", L.T("The drive that you move from"),
                       L.Sentences(L.T("It is only read, and stays as it is, with your accounts on it."),
                                   L.T("Before you give it to somebody, remove Hades from it and choose there to overwrite everything it held.")), false);
            DiskInfo to = Chosen;
            none.Text = !Ready || list.Items.Count > 0 ? "" : L.F("Connect another disk with {0} or more, and it will appear here.", Installer.Words.Size(found.Need));
            move.Text = L.T("Erase and move...");
            move.Visible = Ready && list.Items.Count > 0;
            move.Enabled = to != null;
            var lines = new List<HeroLine>();
            string title;
            if (failed)
            {
                title = L.T("The drive could not be read");
                lines.Add(new HeroLine("usb", L.T("Connect it again, or to another port, and come back to this page.")));
            }
            else if (found == null) title = L.T("Looking at the drives of this PC...");
            else if (found.Refused != null)
            {
                title = L.T("One thing first");
                lines.Add(new HeroLine("note", found.Refused, true));
            }
            else if (to == null) title = L.T("Choose where it goes");
            else
            {
                title = L.F("Hades on your {0}", to.ShownName);
                lines.Add(new HeroLine(to.Removable ? "usb" : "disk", to.Removable ? L.T("What is on this drive now is erased") : L.T("What is on this disk now is erased")));
                lines.Add(new HeroLine("ok", L.T("Your settings and your add-ons go with it")));
                if (found.Encrypted) lines.Add(new HeroLine("shield", L.T("The storage goes encrypted, as it is: on another PC, have its recovery key at hand")));
            }
            hero.Tell(title, lines, move.Visible ? 20 + 58 + 18 : 20);
        }

        public override void Shown()
        {
            DiskInfo d = Of.ToolDrive, before = Chosen;
            card.Shown = d;
            found = null;
            failed = d == null;
            list.Items.Clear();
            Say();
            Again();
            if (failed) return;
            Action<Mover.Offer> show = delegate(Mover.Offer o)
            {
                found = o;
                failed = o == null;
                list.BeginUpdate();
                list.Items.Clear();
                if (Ready) foreach (DiskInfo to in o.Disks) list.Items.Add(to);
                for (int i = 0; i < list.Items.Count; ++i) if (((DiskInfo)list.Items[i]).SameAs(before)) list.SelectedIndex = i;
                list.EndUpdate();
                Say();
                Again();
            };
            if (MainForm.Test != null) { if (MainForm.Test.Move != null) show(MainForm.Test.Move); }
            else Read(delegate { return Mover.Look(d, MainForm.Uefi); }, show);
        }

        // (a disk that is connected appears by itself)
        public override void Devices() { Shown(); }

        public override void Gone()
        {
            base.Gone();
            found = null;
        }

        void Others()
        {
            string said = L.T("The disk that Windows starts from is never offered, nor any with this program or your user files on it.");
            if (found != null) foreach (KeyValuePair<DiskInfo, string> o in found.Others) said += "\r\n\r\n•  " + o.Key.Title + "\r\n    " + o.Value;
            said += "\r\n\r\n" + L.T("To put Hades next to what a disk already has, install it there with this program and put back a copy of your settings.");
            Note.Show(FindForm(), missing.Text, said);
        }

        public override int Arrange(int high)
        {
            int y = Head(Main) + 14;
            MainForm.R(card, 0, y, Main, DriveList.Card);
            y += DriveList.Card + 12;
            box.BackColor = list.BackColor = Ui.Surface;
            int at = 18;
            foreach (FactRow r in new[] { what, stays })
            {
                MainForm.R(r, 20, at, Main - 40, 10);
                int h = Math.Max(46, r.Needed());
                MainForm.R(r, 20, at, Main - 40, h);
                at += h + 12;
            }
            where.Visible = list.Visible = missing.Visible = Ready;
            list.Visible &= list.Items.Count > 0;
            none.Visible = none.Text.Length > 0;
            int need = y + at + 6, all;
            if (Ready)
            {
                where.Font = Ui.F(19f, "medium");
                where.ForeColor = Ui.Text;
                none.Font = Ui.F(16.5f);
                none.ForeColor = Ui.Soft;
                missing.Font = Ui.F(15f);
                Ui.Link(missing);
                at = MainForm.T(where, 20, at + 4, Main - 40, 26) + 8;
                int asked = MainForm.T(none, 20, at, Main - 40);
                need = y + Math.Max(at + DriveList.Row, none.Visible ? asked + 8 : 0) + 8 + 24 + 14;
            }
            need = Math.Max(need, (int)Math.Ceiling(hero.WordsHeight(null) / Ui.Scale) + 20 + 58 + 18 + (int)(hero.DiscY + hero.DiscRadius) + 24);
            all = Math.Max(need, high);
            MainForm.R(box, 0, y, Main, all - y);
            if (Ready)
            {
                int foot = all - y - 14 - 24;
                missing.SetBounds(Ui.S(20), Ui.S(foot), Ui.LabelWidth(missing) + Ui.S(6), Ui.S(24));
                // (whole rows, as in the list of the drives where Hades is put)
                int room = foot - 8 - at, shown = Math.Max(1, Math.Min(list.Items.Count, room / DriveList.Row));
                list.ItemHeight = Ui.S(DriveList.Row);
                MainForm.R(list, 14, at, Main - 28, list.Items.Count > shown ? room : shown * DriveList.Row);
            }
            hero.BackColor = Ui.Hero;
            Hero.Dress(move);
            move.Font = Ui.F(18f, "medium");
            MainForm.R(hero, Main + 16, 0, Side, all);
            MainForm.R(move, 20, all - 20 - 58, Side - 40, 58);
            return need;
        }
    }
}
