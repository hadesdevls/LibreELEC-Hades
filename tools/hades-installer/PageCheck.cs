// LibreELEC Hades installer for Windows: the page that says whether a drive that has Hades is whole, and sends it to be repaired. What is
// looked at is in Check.cs, and the repair is the update of the page of installing.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.Windows.Forms;

namespace Hades.Installer
{
    sealed class CheckPage : ToolPage
    {
        const int Main = 610, Side = Whole - Main - 16;
        readonly DiskCard card = new DiskCard();
        readonly Box box = new Box();
        readonly FactRow[] rows = { new FactRow(), new FactRow(), new FactRow(), new FactRow(), new FactRow() };
        readonly SlimBar bar = new SlimBar();
        readonly Say reads = new Say();
        readonly Hero hero = new Hero();
        readonly PillButton repair = new PillButton(), again = new PillButton();
        DriveCheck found;       // null: it is being looked at, or it could not be (failed)
        bool failed;
        string factsOf;         // the image that the facts are of
        ImageFacts facts;

        public CheckPage(MainForm of) : base(of, true)
        {
            repair.OnBlack = again.OnBlack = again.Outline = true;
            repair.Click += delegate { Of.Repair(card.Shown); };
            again.Click += delegate { Shown(); };
            hero.Controls.AddRange(new Control[] { repair, again });
            box.Controls.AddRange(rows);
            Controls.AddRange(new Control[] { card, box, bar, reads, hero });
        }

        public override void Words()
        {
            base.Words();
            Title.Text = L.T("Check and repair");
            reads.Text = L.T("While it checks, the drive is only read.");
            repair.Text = L.T("Repair");
            again.Text = L.T("Check again");
            card.Shown = Of.ToolDrive;
            if (found != null) Shown(); // (what was found is said in the language that it was looked at in)
            else Say();
        }

        void Say()
        {
            bool running = found == null && !failed;
            CheckRow[] had = found != null ? found.Rows : DriveCheck.Names();
            for (int i = 0; i < rows.Length; ++i) rows[i].Tell(had[i].Sign, had[i].Name, found != null ? had[i].Text : "...", had[i].Broken);
            bar.Visible = running;
            repair.Visible = found != null && found.Broken;
            again.Visible = !running;
            var lines = new List<HeroLine>();
            string title;
            if (running)
            {
                title = L.T("Checking the drive...");
                lines.Add(new HeroLine("speed", L.T("It reads the whole system once. On a slow drive that takes a minute or two.")));
            }
            else if (failed)
            {
                title = L.T("The drive could not be read");
                lines.Add(new HeroLine("usb", L.T("Connect it again, or to another port, and check it again.")));
            }
            else if (found.Broken)
            {
                title = L.T("It can be repaired");
                lines.Add(new HeroLine("refresh", L.T("The system and what starts it are written again from the image in \"Install\", with its update.")));
                lines.Add(new HeroLine("ok", L.T("Your settings and your add-ons stay as they are")));
            }
            else
            {
                title = L.T("Everything is in its place");
                lines.Add(new HeroLine("ok", L.T("There is nothing to repair.")));
            }
            hero.Tell(title, lines, running ? 20 : 20 + 48 + (repair.Visible ? 10 + 58 : 0) + 18);
        }

        public override void Shown()
        {
            DiskInfo d = Of.ToolDrive;
            card.Shown = d;
            found = null;
            failed = d == null;
            bar.Value = 0;
            Say();
            Again();
            if (failed) return;
            if (MainForm.Test != null)
            {
                found = MainForm.Test.Check;
                Say();
                Again();
                return;
            }
            string name;
            bool signed;
            ImagePlan image = Of.ReadyImage(out name, out signed);
            ImageFacts had = image != null && factsOf == image.Path ? facts : null;
            Read(delegate(Func<bool> stop)
            {
                if (image != null && had == null)
                    try { had = ImageFacts.Of(image, stop); }
                    catch (OperationCanceledException) { throw; }
                    catch (Exception e) { Log.Line("check: the image: " + e.Message); }
                int last = -1;
                return DriveCheck.Run(d, had == null || had.Kernel == null || had.System == null ? null : new ImageFacts { Kernel = had.Kernel, System = had.System, Name = name, Signed = signed },
                                      delegate(string stage, long done, long total)
                {
                    int now = total > 0 ? (int)(done * 1000 / total) : 0;
                    if (now == last || stop()) return;
                    last = now;
                    try { BeginInvoke((Action)delegate { if (found == null) bar.Value = now; }); }
                    catch (InvalidOperationException) { } // (the window is closing)
                }, stop);
            }, delegate(DriveCheck c)
            {
                if (had != null) { facts = had; factsOf = image.Path; }
                found = c;
                failed = c == null;
                Say();
                Again();
            });
        }

        public override void Gone()
        {
            base.Gone();
            found = null;
        }

        public override Control First { get { return again.Visible ? again : (Control)Back; } }

        public override int Arrange(int high)
        {
            int y = Head(Main) + 14;
            MainForm.R(card, 0, y, Main, DriveList.Card);
            y += DriveList.Card + 12;
            box.BackColor = Ui.Surface;
            int at = 18;
            foreach (FactRow r in rows)
            {
                MainForm.R(r, 20, at, Main - 40, 10);
                int h = Math.Max(46, r.Needed());
                MainForm.R(r, 20, at, Main - 40, h);
                at += h + 12;
            }
            int need = y + at + 6 + 34;
            hero.BackColor = Ui.Hero;
            Hero.Dress(repair, again);
            repair.Font = Ui.F(18f, "medium");
            again.Font = Ui.F(16f, "medium");
            MainForm.R(hero, Main + 16, 0, Side, high);
            need = Math.Max(need, (int)Math.Ceiling(hero.WordsHeight(null) / Ui.Scale) + hero.Foot + (int)(hero.DiscY + hero.DiscRadius) + 24);
            int tall = Math.Max(need, high);
            MainForm.R(box, 0, y, Main, tall - y - 34);
            reads.Font = Ui.F(15f);
            reads.ForeColor = Ui.Faint;
            MainForm.R(bar, 4, tall - 26, 160, 20);
            MainForm.T(reads, bar.Visible ? 178 : 4, tall - 26, Main - 182, 20);
            MainForm.R(hero, Main + 16, 0, Side, tall);
            MainForm.R(again, 20, tall - 20 - 48, Side - 40, 48);
            MainForm.R(repair, 20, tall - 20 - 48 - 10 - 58, Side - 40, 58);
            return need;
        }
    }
}
