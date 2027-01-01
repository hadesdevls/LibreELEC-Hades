// LibreELEC Hades installer for Windows: the page where a person keeps part of a USB drive for films, in an installation from scratch. What
// is written of it is in Films.cs.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.Windows.Forms;

namespace Hades.Installer
{
    sealed class FilmsPage : ToolPage
    {
        const int Side = 20, Inner = Whole - 2 * Side;
        const long GiB = 1L << 30;
        readonly Say about = new Say();
        readonly Box box = new Box();
        readonly ThemedCheck keep = new ThemedCheck();
        readonly Choice sizes = new Choice();
        readonly FactRow seen = new FactRow(), stays = new FactRow(), other = new FactRow();
        readonly PillButton ok = new PillButton();
        readonly List<int> offered = new List<int>();
        bool filling;       // the page shows what there is: nobody is choosing

        public FilmsPage(MainForm of) : base(of, true)
        {
            keep.CheckedChanged += delegate { Take(); };
            sizes.Chosen = Take;
            ok.Click += delegate { Of.Go(Page.Install); };
            box.Controls.AddRange(new Control[] { keep, sizes, seen, stays, other });
            Controls.AddRange(new Control[] { about, box, ok });
        }

        protected override Page From { get { return Page.Options; } }
        public override Control First { get { return keep; } }

        public override void Words()
        {
            base.Words();
            Title.Text = L.T("Space for films");
            about.Text = L.T("Part of the USB drive where Hades goes, for your films, your music and your photos. It is made when Hades is installed from scratch: " +
                             "an update neither makes it nor touches it.");
            keep.Text = L.T("Keep a space for films on the drive");
            keep.Detail = L.T("Without it, the whole drive is for Hades, as always.");
            sizes.Words(L.T("How the drive is divided"));
            seen.Tell("film", L.T("Where you see it"), L.T("In Windows, on a Mac and in Linux it is a drive called “Films”, and you copy to it as to any other. Hades shows it " +
                                                           "with your drives."), false);
            stays.Tell("disk", L.T("The sizes stay as you choose them"), L.T("Hades keeps its add-ons, its library and its settings in its own part. To share the drive out " +
                                                                             "another way later, it has to be installed again."), false);
            other.Tell("pc", L.T("Only on a USB drive"), L.T("On a disk inside the PC, Hades leaves the rest of the disk to Windows: keep your films there."), false);
            ok.Text = L.T("Done");
            Fill();
        }

        public override void Shown() { Fill(); }

        // The sizes that fit on the drive that is chosen; with none, those that fit on most
        void Fill()
        {
            DiskInfo d = Of.FilmsDrive;
            int most = d != null ? Films.Most(d.Size) : 128, now = Of.FilmsHades > 0 ? Of.FilmsHades : d != null ? Films.Offered(d.Size) : 0;
            now = Math.Min(now, most);
            filling = true;
            offered.Clear();
            sizes.Box.Items.Clear();
            foreach (int gb in new[] { Films.FewestGB, 16, 24, 32, 48, 64, 96, 128, 192, 256, 384, 512, 768, 1024, 1536, 2048, 3072, 4096 })
                if (gb <= most) offered.Add(gb);
            if (now > 0 && !offered.Contains(now)) { offered.Add(now); offered.Sort(); }
            if (d == null) { offered.Insert(0, 0); sizes.Box.Items.Add(L.T("Recommended for the drive")); }
            foreach (int gb in offered)
                if (gb > 0) sizes.Box.Items.Add(d == null ? L.F("{0} GB for Hades, the rest for films", gb)
                                                          : L.F("{0} GB for Hades, {1} for films", gb, Installer.Words.Size(new Films(d.Size, gb * GiB).Size)));
            sizes.Box.SelectedIndex = Math.Max(0, offered.IndexOf(now));
            keep.Checked = Of.FilmsWanted;
            filling = false;
            State();
        }

        void Take()
        {
            if (filling) return;
            Of.FilmsWanted = keep.Checked;
            int i = sizes.Box.SelectedIndex;
            if (i >= 0) Of.FilmsHades = offered[i];
            State();
        }

        void State() { sizes.Enabled = keep.Checked; }

        public override void Gone()
        {
            base.Gone();
            Of.AnswersChanged();
        }

        public override int Arrange(int high)
        {
            int y = Head(Whole) + 6;
            about.Font = Ui.F(16f);
            about.ForeColor = Ui.Soft;
            y = MainForm.T(about, 0, y, Whole, 22) + 14;
            box.BackColor = keep.BackColor = Ui.Surface;
            keep.Font = Ui.F(17f, "medium");
            int at = 16;
            MainForm.R(keep, Side, at, Inner, 10);
            int tall = keep.Needed(58);
            MainForm.R(keep, Side, at, Inner, tall);
            at += tall + 12;
            at += sizes.Arrange(Side, at, 520) + 18;
            foreach (FactRow r in new[] { seen, stays, other })
            {
                MainForm.R(r, Side, at, Inner, 10);
                tall = Math.Max(46, r.Needed());
                MainForm.R(r, Side, at, Inner, tall);
                at += tall + 14;
            }
            const int foot = 48;
            int room = Math.Max(at + 4, high - y - 14 - foot);
            MainForm.R(box, 0, y, Whole, room);
            ok.Font = Ui.F(17f, "medium");
            ok.BackColor = Ui.Primary;
            ok.ForeColor = Ui.PrimaryText;
            int yes = Math.Max(170, (int)(Ui.ButtonWidth(ok) / Ui.Scale) + 1);
            MainForm.R(ok, Whole - yes, y + room + 14, yes, foot);
            return y + at + 4 + 14 + foot;
        }
    }
}
