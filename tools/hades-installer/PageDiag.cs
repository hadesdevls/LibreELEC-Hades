// LibreELEC Hades installer for Windows: the page that copies what the diagnostics of a drive saved into a folder of this PC, after saying
// what is personal in it. The copy is made in DiagCopy.cs.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.IO;
using System.Windows.Forms;

namespace Hades.Installer
{
    sealed class DiagPage : ToolPage
    {
        const int Main = 610, Side = Whole - Main - 16;
        readonly DiskCard card = new DiskCard();
        readonly Box box = new Box();
        readonly FactRow what = new FactRow(), hidden = new FactRow(), stays = new FactRow(), where = new FactRow();
        readonly Hero hero = new Hero();
        readonly PillButton save = new PillButton();
        DiagCopy found;         // null: it is being read, or it could not be (failed)
        bool failed, saving;
        string wrong;           // why the last copy was not made

        public DiagPage(MainForm of) : base(of, true)
        {
            save.OnBlack = true;
            save.Click += delegate { Ask(); };
            hero.Controls.Add(save);
            box.Controls.AddRange(new Control[] { what, hidden, stays, where });
            Controls.AddRange(new Control[] { card, box, hero });
        }

        public override void Words()
        {
            base.Words();
            Title.Text = L.T("Save the diagnostics here");
            save.Text = L.T("Choose a folder...");
            card.Shown = card.Shown ?? Of.ToolDrive;
            Say();
        }

        void Say()
        {
            bool reading = found == null && !failed, any = found != null && found.Starts > 0, saved = found != null && found.Where != null;
            string raw = found == null || found.LeftOut == 0 ? "" : L.P(found.LeftOut,
                "{0} folder stays on the drive: Hades has not taken the names and the addresses out of it yet. Start it once, and it does.",
                "{0} folders stay on the drive: Hades has not taken the names and the addresses out of them yet. Start it once, and it does.");
            string has = reading ? "..." : failed ? L.T("It was not read.")
                       : !any ? raw.Length > 0 ? raw : L.T("Nothing yet. It saves them once you turn on \"Save diagnostics at every start\" in the settings of LibreELEC Hades (System), or here when you update it.")
                       : L.Sentences(L.P(found.Starts, "{0} start of the PC, {1}.", "{0} starts of the PC, {1}.", Installer.Words.Size(found.Bytes)),
                                     raw,
                                     found.Damaged > 0 ? L.P(found.Damaged, "{0} file or folder could not be read.", "{0} files or folders could not be read.") : "");
            what.Tell("file", L.T("What Hades saved"), has, false);
            hidden.Tell("shield", L.T("What was removed"),
                        L.T("The addresses of your network, the names of this PC, of your Wi-Fi and of your Bluetooth devices, serial numbers, passwords and keys, and the titles of films and songs."), false);
            stays.Tell("tv", L.T("What is kept, because it tells one PC from another"),
                       L.T("Your add-ons, the make and model of your TV, sound, disks, graphics card and PC, the public servers that were used, and your time zone. The name of a film or of a drive may be left in some line."), false);
            where.Tell("disk", saved ? L.T("Where it is") : L.T("Where it goes"),
                       saved ? L.Piece(found.Where) + "\n" + L.T("Nothing was sent. No filter is perfect: look at the files before you give them to anyone.") : L.T("Into a folder that you choose, and nowhere else: nothing is sent. No filter is perfect: look at the files before you give them to anyone."), false);
            save.Visible = any && !saving;
            save.Outline = saved;
            var lines = new List<HeroLine>();
            string title;
            if (reading) title = L.T("Looking at what it saved...");
            else if (failed)
            {
                title = L.T("The drive could not be read");
                lines.Add(new HeroLine("usb", L.T("Connect it again, or to another port, and come back to this page.")));
            }
            else if (!any)
            {
                title = raw.Length > 0 ? L.T("Start Hades once first") : L.T("There is nothing saved");
                if (raw.Length == 0) lines.Add(new HeroLine("pulse", L.T("With the diagnostics on, start the PC with Hades, wait five minutes, turn it off from its menu and come back here.")));
            }
            else if (saving) title = L.T("Copying...");
            else if (saved)
            {
                title = L.T("Copied");
                lines.Add(new HeroLine("ok", L.P(found.Files, "{0} file, checked against that of the drive", "{0} files, checked one by one against those of the drive")));
                lines.Add(new HeroLine("file", L.T("README.txt, in the folder, says what each file is")));
            }
            else
            {
                title = L.T("Ready to copy");
                lines.Add(new HeroLine("shield", L.T("The drive is only read, and what it saved stays on it")));
            }
            if (wrong != null && any && !saving && !saved) lines.Insert(0, new HeroLine("note", L.F("The copy was not made: {0}", wrong), true));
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
            Action<DiagCopy> show = delegate(DiagCopy c)
            {
                found = c;
                failed = c == null;
                Say();
                Again();
            };
            if (MainForm.Test != null) { if (MainForm.Test.Diag != null) show(MainForm.Test.Diag); }
            else Read(delegate { return DiagCopy.Of(d); }, show);
        }

        void Ask()
        {
            using (var dialog = new FolderBrowserDialog())
            {
                dialog.Description = L.T("The copy is made in a new folder inside the one that you choose.");
                dialog.SelectedPath = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
                if (dialog.ShowDialog(FindForm()) == DialogResult.OK) Copy(dialog.SelectedPath);
            }
        }

        internal void Copy(string into)
        {
            DiagCopy copy = found;
            saving = true;
            wrong = null;
            copy.Where = null;
            Say();
            Again();
            Read(delegate(Func<bool> stop)
            {
                try { copy.Save(into, DateTime.Now, stop); return ""; }
                catch (OperationCanceledException) { throw; }
                catch (Exception e) { Log.Line("diagnostics: " + e); return e.Message; }
            }, delegate(string why)
            {
                saving = false;
                wrong = string.IsNullOrEmpty(why) ? null : why;
                Say();
                Again();
                if (save.Visible) save.Focus();
            });
        }

        public override void Gone()
        {
            base.Gone();
            found = null;
        }

        public override Control First { get { return save.Visible ? save : (Control)Back; } }

        public override int Arrange(int high)
        {
            int y = Head(Main) + 14;
            MainForm.R(card, 0, y, Main, DriveList.Card);
            y += DriveList.Card + 12;
            box.BackColor = Ui.Surface;
            int at = 18;
            foreach (FactRow r in new[] { what, hidden, stays, where })
            {
                MainForm.R(r, 20, at, Main - 40, 10);
                int h = Math.Max(46, r.Needed());
                MainForm.R(r, 20, at, Main - 40, h);
                at += h + 12;
            }
            int need = y + at + 6;
            hero.BackColor = Ui.Hero;
            Hero.Dress(save);
            save.Font = Ui.F(18f, "medium");
            MainForm.R(hero, Main + 16, 0, Side, high);
            need = Math.Max(need, (int)Math.Ceiling(hero.WordsHeight(null) / Ui.Scale) + hero.Foot + (int)(hero.DiscY + hero.DiscRadius) + 24);
            int tall = Math.Max(need, high);
            MainForm.R(box, 0, y, Main, tall - y);
            MainForm.R(hero, Main + 16, 0, Side, tall);
            MainForm.R(save, 20, tall - 20 - 58, Side - 40, 58);
            return need;
        }
    }
}
