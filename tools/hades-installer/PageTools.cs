// LibreELEC Hades installer for Windows: the page of the tools, and what the page of each tool is made on.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Drawing;
using System.Windows.Forms;

namespace Hades.Installer
{
    // A page of the window that is not one of the steps of installing: made the first time that it is opened, so that who only installs has
    // nothing of it. It shows what other files work out: nothing of the disks is decided in a page. Its sizes are unscaled, as those of the
    // window (MainForm.R).
    abstract class ToolPage : Panel
    {
        protected const int Whole = MainForm.Whole;
        protected readonly MainForm Of;
        protected readonly PillButton Back = new PillButton();
        protected readonly Say Title = new Say();
        volatile int asked;

        protected ToolPage(MainForm of, bool returns)
        {
            Of = of;
            Visible = false;
            if (returns)
            {
                Back.Sign = "back";
                Back.Outline = true;
                Back.Click += delegate { Of.Go(From); };
                Controls.Add(Back);
            }
            Controls.Add(Title);
        }

        // The page that it was opened from: there goes Back
        protected virtual Page From { get { return Page.Tools; } }

        // The texts, in the language of now
        public virtual void Words() { Back.AccessibleName = L.T("Back"); }

        // Where each thing goes, with the colours of now, in a page of that height; how tall it has to be
        public abstract int Arrange(int high);

        // It is writing on a drive: neither another page nor the end of the program until it has done
        public virtual bool Working { get { return false; } }

        // It comes on show; it goes (what it was reading is not wanted any more)
        public virtual void Shown() { }
        public virtual void Gone() { ++asked; }
        // A device came or went
        public virtual void Devices() { }

        // What the keyboard starts at
        public virtual Control First { get { return Back; } }

        // The way back and the title; the foot of the two
        protected int Head(int width)
        {
            BackColor = Ui.Back;
            Title.Font = Ui.F(27f, "semi");
            Title.ForeColor = Ui.Text;
            // (the first letter of a large text starts a little after its place: over the text under it, it goes back so much)
            if (Back.Parent == null) return MainForm.T(Title, -2, 0, width + 2, 34);
            MainForm.R(Back, 0, 0, 44, 44);
            return Math.Max(44, MainForm.T(Title, 58, 4, width - 58, 36));
        }

        // Something read off the thread of the window: work is told whether it is still wanted, and done has what it gave (default(T) where it
        // failed, which is in the log), in the thread of the window. What was read before and has not ended is not wanted any more.
        protected void Read<T>(Func<Func<bool>, T> work, Action<T> done)
        {
            int mine = ++asked;
            var worker = new BackgroundWorker();
            worker.DoWork += delegate(object s, DoWorkEventArgs e) { e.Result = work(delegate { return mine != asked; }); };
            worker.RunWorkerCompleted += delegate(object s, RunWorkerCompletedEventArgs e)
            {
                if (e.Error != null && !(e.Error is OperationCanceledException)) Log.Line(GetType().Name + ": " + e.Error);
                if (IsDisposed || mine != asked) return;
                done(e.Error == null ? (T)e.Result : default(T));
            };
            worker.RunWorkerAsync();
        }

        // Its layout again, after something of it changed
        protected void Again() { Of.ArrangeTool(); }
    }

    // The tools: what this PC gives, and what is done with a drive that has Hades
    sealed class ToolsPage : ToolPage
    {
        readonly Say about = new Say(), which = new Say(), none = new Say();
        readonly Tile look = new Tile();
        readonly Box box = new Box();
        readonly DriveList list = new DriveList();
        readonly RowButton check = new RowButton(), copy = new RowButton(), move = new RowButton(), diag = new RowButton(), remove = new RowButton(), dark = new RowButton(), older = new RowButton();
        bool reading;

        public ToolsPage(MainForm of) : base(of, false)
        {
            look.Sign = "tv";
            look.Click += delegate { Of.Go(Page.Look); };
            check.Sign = "shield";
            check.Click += delegate { Of.Go(Page.Check); };
            copy.Sign = "copy";
            copy.Click += delegate { Of.Go(Page.Copy); };
            move.Sign = "move";
            move.Click += delegate { Of.Go(Page.Move); };
            diag.Sign = "file";
            diag.Click += delegate { Of.Go(Page.Diag); };
            remove.Sign = "remove";
            remove.Click += delegate { Of.RemoveFrom(Drive); };
            dark.Sign = "phone";
            dark.Click += delegate { Of.Go(Page.Key); };
            older.Sign = "past";
            older.Click += delegate { Of.Go(Page.Back); };
            list.SelectedIndexChanged += delegate { State(); };
            box.Controls.AddRange(new Control[] { which, list, none, older, dark, check, copy, move, diag, remove });
            Controls.AddRange(new Control[] { about, look, box });
        }

        public DiskInfo Drive { get { return list.SelectedItem as DiskInfo; } }
#if HADES_TESTS
        public bool Choose(DiskInfo disk)
        {
            for (int i = 0; i < list.Items.Count; ++i) if (((DiskInfo)list.Items[i]).SameAs(disk)) { list.SelectedIndex = i; return true; }
            return false;
        }
#endif
        public override Control First { get { return look; } }

        public override void Words()
        {
            Title.Text = L.T("Tools");
            about.Text = L.T("None of them changes anything until you say so");
            look.Text = L.T("What you will have on this PC");
            look.Detail = L.T("Your graphics card, your TV and your sound, before you install anything");
            which.Text = L.T("A drive that has Hades");
            list.AccessibleName = which.Text;
            check.Text = L.T("Check and repair");
            check.Detail = L.T("Checks whether the drive is whole, and puts it right without touching your settings");
            copy.Text = L.T("Copy the settings");
            copy.Detail = L.T("Your add-ons, your accounts and your settings, in a file of this PC with a password");
            move.Text = L.T("Move to another disk");
            move.Detail = L.T("Hades and everything on it, to a faster disk for example");
            diag.Text = L.T("Save the diagnostics here");
            diag.Detail = L.T("Copies what Hades saved into a folder of this PC, also from a disk inside it");
            remove.Text = L.T("Remove LibreELEC Hades...");
            remove.Detail = L.T("Deletes it and leaves the space to Windows");
            dark.Text = L.T("The TV shows nothing");
            dark.Detail = L.T("See why from your phone, and ask Hades for a picture that any TV shows");
            older.Text = L.T("Go back to the previous version");
            older.Detail = L.T("If an update gives you trouble: your settings stay");
            State();
        }

        void State()
        {
            check.Enabled = copy.Enabled = move.Enabled = diag.Enabled = remove.Enabled = dark.Enabled = older.Enabled = Drive != null;
            none.Text = list.Items.Count > 0 ? "" : reading ? L.T("Looking at the drives of this PC...")
                      : L.T("Connect the drive that has Hades, and it will appear here. If it is inside this PC, it is found automatically.");
            none.Visible = list.Items.Count == 0;
            list.Visible = list.Items.Count > 0;
        }

        public override void Shown()
        {
            MainForm.TestData test = MainForm.Test;
            Action<List<DiskInfo>> show = delegate(List<DiskInfo> drives)
            {
                reading = false;
                DiskInfo before = Drive;
                list.BeginUpdate();
                list.Items.Clear();
                foreach (DiskInfo d in drives ?? new List<DiskInfo>()) list.Items.Add(d);
                for (int i = 0; i < list.Items.Count; ++i) if (((DiskInfo)list.Items[i]).SameAs(before)) list.SelectedIndex = i;
                if (list.SelectedIndex < 0 && list.Items.Count > 0) list.SelectedIndex = 0;
                list.EndUpdate();
                State();
                Again();
            };
            if (test != null) { show(test.Disks.FindAll(delegate(DiskInfo d) { return d.HasHades; })); return; }
            reading = true;
            State();
            Read(delegate { return Disks.WithHades("the tools"); }, show);
        }

        public override void Devices() { Shown(); }

        public override int Arrange(int high)
        {
            int y = Head(Whole);
            about.Font = Ui.F(16.5f);
            about.ForeColor = Ui.Soft;
            y = MainForm.T(about, 0, y, Whole, 22) + 14;
            MainForm.R(look, 0, y, Whole, 10);
            int tall = look.Needed(160);
            MainForm.R(look, 0, y, Whole, tall);
            y += tall + 14;

            box.BackColor = list.BackColor = Ui.Surface;
            which.Font = Ui.F(19f, "medium");
            which.ForeColor = Ui.Text;
            none.Font = Ui.F(16.5f);
            none.ForeColor = Ui.Soft;
            list.ItemHeight = Ui.S(DriveList.Row);
            const int left = 452, right = Whole - left - 14 - 14 - 16;
            int inner = Math.Max(MainForm.T(which, 18, 16, left - 18, 26) + 12, 54), at = 14;
            foreach (RowButton b in new[] { check, copy, move, diag, remove })
            {
                MainForm.R(b, 14 + left + 16, at, right, 10);
                int h = b.Needed(82);
                MainForm.R(b, 14 + left + 16, at, right, h);
                at += h + 10;
            }
            // (the two for when something goes wrong, under the list: the window does not grow for them, and the list has one row at the least)
            MainForm.R(dark, 14, 0, left, 10);
            MainForm.R(older, 14, 0, left, 10);
            int one = dark.Needed(82), two = older.Needed(82), own = one + 10 + two;
            int most = Math.Max(at + 4, inner + DriveList.Row + 6 + own + 10), room = Math.Max(most, high - y);
            MainForm.R(box, 0, y, Whole, room);
            MainForm.R(dark, 14, room - 14 - one, left, one);
            MainForm.R(older, 14, room - 14 - own, left, two);
            // (whole rows, as in the list of the drives where Hades is put)
            int free = room - inner - own - 14 - 10, shown = Math.Min(list.Items.Count, (free + 8) / DriveList.Row);
            MainForm.R(list, 14, inner, left, list.Items.Count > shown ? free : Math.Max(1, shown) * DriveList.Row);
            MainForm.T(none, 18, inner, left - 18);
            return y + most;
        }
    }
}
