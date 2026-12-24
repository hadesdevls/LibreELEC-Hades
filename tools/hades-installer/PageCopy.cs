// LibreELEC Hades installer for Windows: the page that copies the settings of a drive that has Hades into a file of this PC, with a password.
// The copy is made in SettingsCopy.cs.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.IO;
using System.Windows.Forms;

namespace Hades.Installer
{
    sealed class CopyPage : ToolPage
    {
        const int Main = 610, Side = Whole - Main - 16;
        readonly DiskCard card = new DiskCard();
        readonly Box box = new Box();
        readonly FactRow what = new FactRow(), back = new FactRow(), where = new FactRow();
        readonly Field password = new Field(true, 256), again = new Field(true, 256);
        readonly ThemedCheck open = new ThemedCheck();
        readonly LinkLabel more = new LinkLabel();
        readonly Hero hero = new Hero();
        readonly PillButton save = new PillButton();
        SettingsCopy found;     // null: it is being read, or it could not be (failed)
        bool failed, saving, advanced;
        string wrong;           // why the last copy was not made
        int permille;

        public CopyPage(MainForm of) : base(of, true)
        {
            save.OnBlack = true;
            save.Click += delegate { if (Done) Another(); else Ask(); };
            hero.Controls.Add(save);
            password.Typed = again.Typed = delegate { Say(); };
            open.CheckedChanged += delegate { Say(); Again(); };
            more.LinkClicked += delegate { advanced = true; Say(); Again(); open.Focus(); };
            box.Controls.AddRange(new Control[] { what, password, again, more, open, back, where });
            Controls.AddRange(new Control[] { card, box, hero });
        }

        public override void Words()
        {
            base.Words();
            Title.Text = L.T("Copy the settings");
            password.Words(L.T("A password for the copy"), L.F("{0} letters or more. Hades asks for it when you put the copy back.", SettingsCopy.PasswordLeast));
            again.Words(L.T("The same one again"), L.T("It is not kept anywhere: without it nobody opens the copy, not even you."));
            more.Text = L.T("Advanced");
            open.Text = L.T("Without a password");
            open.Detail = L.T("Whoever has the file can read what is in it.");
            card.Shown = card.Shown ?? Of.ToolDrive;
            Say();
        }

        bool Ready { get { return found != null && found.PutAway && found.Files > 0; } }
        bool Done { get { return found != null && found.Where != null; } }
        bool Chosen { get { return open.Checked || password.Value.Length >= SettingsCopy.PasswordLeast && password.Value == again.Value; } }

        void Say()
        {
            bool reading = found == null && !failed;
            string has = reading ? "..." : failed ? L.T("It was not read.") : !found.PutAway || found.Files == 0 ? L.T("Nothing yet.")
                       : L.P(found.Files, "{0} file, {1}: the add-ons with their accounts, the settings of Hades and of Kodi, the library, the Wi-Fi.",
                                          "{0} files, {1}: the add-ons with their accounts, the settings of Hades and of Kodi, the library, the Wi-Fi.", Installer.Words.Size(found.Bytes));
            if (found != null && found.LeftOut) has = L.Sentences(has, L.T("What the Docker add-on keeps stays on the drive."));
            what.Tell("copy", L.T("What is copied"), has, false);
            back.Tell("tv", L.T("How it is put back"), L.T("In Hades: the settings of LibreELEC, System, Restore Backup. Take the file there on a USB drive."), false);
            where.Tell("file", Done ? L.T("Where it is") : L.T("Where it goes"),
                       Done ? found.Where : L.T("Into a folder that you choose, and nowhere else. The films and the music are not copied."), false);
            password.Enabled = again.Enabled = !open.Checked && !saving;
            open.Enabled = !saving;
            again.Wrong = !open.Checked && again.Value.Length > 0 && again.Value != password.Value;
            password.Wrong = !open.Checked && password.Value.Length > 0 && password.Value.Length < SettingsCopy.PasswordLeast;
            save.Visible = Ready && !saving;
            save.Text = Done ? L.T("Make another copy") : L.T("Choose a folder...");
            save.Enabled = Done || Chosen;
            save.Outline = Done;
            var lines = new List<HeroLine>();
            string title;
            if (reading) title = L.T("Looking at its settings...");
            else if (failed)
            {
                title = L.T("The drive could not be read");
                lines.Add(new HeroLine("usb", L.T("Connect it again, or to another port, and come back to this page.")));
            }
            else if (found.Encrypted)
            {
                title = L.T("The storage of this drive is encrypted");
                lines.Add(new HeroLine("shield", SettingsCopy.FromHades));
            }
            else if (!found.PutAway)
            {
                title = L.T("Turn Hades off from its menu first");
                lines.Add(new HeroLine("pulse", SettingsCopy.NotPutAway));
            }
            else if (found.Files == 0)
            {
                title = L.T("Start Hades once first");
                lines.Add(new HeroLine("tv", L.T("It makes its settings the first time that it starts.")));
            }
            else if (saving) title = L.F("Copying: {0}%", permille / 10);
            else if (Done)
            {
                title = L.T("Copied");
                lines.Add(new HeroLine("ok", L.T("It was read back, and it is whole")));
                lines.Add(new HeroLine("shield", L.T("The drive was only read: its settings are where they were")));
            }
            else
            {
                title = L.T("Ready to copy");
                if (!Chosen) lines.Add(new HeroLine("note", L.T("Write a password twice, and choose where it goes")));
                lines.Add(new HeroLine("shield", L.T("The drive is only read")));
            }
            if (wrong != null && Ready && !saving && !Done) lines.Insert(0, new HeroLine("note", L.F("The copy was not made: {0}", wrong), true));
            hero.Tell(title, lines, save.Visible ? 20 + 58 + 18 : 20);
        }

        public override void Shown()
        {
            DiskInfo d = Of.ToolDrive;
            card.Shown = d;
            found = null;
            saving = false;
            wrong = null;
            failed = d == null;
            Say();
            Again();
            if (failed) return;
            Action<SettingsCopy> show = delegate(SettingsCopy c)
            {
                found = c;
                failed = c == null;
                Say();
                Again();
            };
            if (MainForm.Test != null) { if (MainForm.Test.Copy != null) show(MainForm.Test.Copy); }
            else Read(delegate(Func<bool> stop) { return SettingsCopy.Of(d, stop); }, show);
        }

        void Another()
        {
            found.Where = null;
            Say();
            Again();
            password.Box.Focus();
        }

        void Ask()
        {
            using (var dialog = new FolderBrowserDialog())
            {
                dialog.Description = L.T("The copy is a new file in the folder that you choose.");
                dialog.SelectedPath = Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments);
                if (dialog.ShowDialog(FindForm()) == DialogResult.OK) Copy(dialog.SelectedPath);
            }
        }

        internal void Copy(string into)
        {
            DiskInfo d = card.Shown;
            string secret = open.Checked ? null : password.Value;
            saving = true;
            wrong = null;
            permille = 0;
            Say();
            Again();
            SettingsCopy made = null;
            Action<int> progress = delegate(int now)
            {
                if (now / 10 == permille / 10) return;
                permille = now;
                if (IsHandleCreated) BeginInvoke((Action)delegate { if (saving) Say(); });
            };
            Read(delegate(Func<bool> stop)
            {
                try { made = SettingsCopy.Save(d, into, secret, DateTime.Now, progress, stop); return ""; }
                catch (OperationCanceledException) { throw; }
                catch (Exception e) { Log.Line("settings copy: " + e); return e.Message; }
            }, delegate(string why)
            {
                saving = false;
                wrong = string.IsNullOrEmpty(why) ? null : why;
                if (made != null)
                {
                    found = made;
                    password.Value = again.Value = "";
                }
                Say();
                Again();
                if (save.Visible) save.Focus();
            });
        }

        // (what was typed does not stay behind)
        public override void Gone()
        {
            base.Gone();
            found = null;
            password.Value = again.Value = "";
            open.Checked = advanced = false;
        }

        public override Control First { get { return Back; } }

        public override int Arrange(int high)
        {
            int y = Head(Main) + 14;
            MainForm.R(card, 0, y, Main, DriveList.Card);
            y += DriveList.Card + 12;
            box.BackColor = open.BackColor = Ui.Surface;
            int at = 18;
            Action<FactRow> row = delegate(FactRow r)
            {
                MainForm.R(r, 20, at, Main - 40, 10);
                int h = Math.Max(46, r.Needed());
                MainForm.R(r, 20, at, Main - 40, h);
                at += h + 12;
            };
            row(what);
            const int half = (Main - 40 - 16) / 2;
            password.Visible = again.Visible = !Done;
            more.Visible = !advanced && !Done;
            open.Visible = advanced && !Done;
            if (!Done)
            {
                at += Math.Max(password.Arrange(20, at, half), again.Arrange(20 + half + 16, at, half)) + 8;
                if (more.Visible)
                {
                    more.Font = Ui.F(15f);
                    Ui.Link(more);
                    more.SetBounds(Ui.S(24), Ui.S(at), Ui.LabelWidth(more) + Ui.S(6), Ui.S(24));
                    at += 24 + 14;
                }
                else
                {
                    open.Font = Ui.F(16f, "medium");
                    MainForm.R(open, 18, at, Main - 36, 10);
                    int tall = open.Needed(54);
                    MainForm.R(open, 18, at, Main - 36, tall);
                    at += tall + 12;
                }
            }
            row(back);
            row(where);
            int need = y + at + 6;
            hero.BackColor = Ui.Hero;
            Hero.Dress(save);
            save.Font = Ui.F(18f, "medium");
            MainForm.R(hero, Main + 16, 0, Side, high);
            need = Math.Max(need, (int)Math.Ceiling(hero.WordsHeight(null) / Ui.Scale) + hero.Foot + (int)(hero.DiscY + hero.DiscRadius) + 24);
            int all = Math.Max(need, high);
            MainForm.R(box, 0, y, Main, all - y);
            MainForm.R(hero, Main + 16, 0, Side, all);
            MainForm.R(save, 20, all - 20 - 58, Side - 40, 58);
            return need;
        }
    }
}
