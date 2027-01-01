// LibreELEC Hades installer for Windows: the window (MainForm), the pages of the tools: which one is on show, and what they ask of it.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.Windows.Forms;

namespace Hades.Installer
{
    sealed partial class MainForm
    {
        readonly Dictionary<Page, ToolPage> tools = new Dictionary<Page, ToolPage>(); // those that were opened
        ToolPage tool;           // the one that is on show, if one is

        static bool IsTool(Page p) { return p >= Page.Tools; }

        ToolPage Make(Page p)
        {
            switch (p)
            {
                case Page.Look: return new LookPage(this);
                case Page.Check: return new CheckPage(this);
                case Page.Diag: return new DiagPage(this);
                case Page.Copy: return new CopyPage(this);
                case Page.Move: return new MovePage(this);
                case Page.Key: return new KeyPage(this);
                case Page.Back: return new BackPage(this);
                case Page.Setup: return new SetupPage(this);
                case Page.Films: return new FilmsPage(this);
                default: return new ToolsPage(this);
            }
        }

        // The page of a tool that is to be on show (null: none is)
        void ShowTool(Page now)
        {
            ToolPage next = null;
            if (IsTool(now) && !tools.TryGetValue(now, out next))
            {
                next = Make(now);
                tools[now] = next;
                next.Words();
                Controls.Add(next);
                rail.TabIndex = Controls.Count; // (the bar stays the last stop of the Tab key)
            }
            if (next == tool) return;
            ToolPage before = tool;
            tool = next;
            if (before != null)
            {
                before.Visible = false;
                before.Gone();
            }
            if (next == null) return;
            ArrangeTool();
            next.Visible = true;
            next.Shown();
        }

        // The page of the tool on show laid out again; the window grows where a translation makes it taller (Stand)
        internal void ArrangeTool()
        {
            if (tool == null) return;
            tool.SetBounds(Ui.S(Left0), Ui.S(Edge), Ui.S(Whole), Ui.S(windowHigh - 2 * Edge));
            int need = tool.Arrange(windowHigh - 2 * Edge) + 2 * Edge;
            if (need > windowHigh)
            {
                windowHigh = need;
                tool.SetBounds(Ui.S(Left0), Ui.S(Edge), Ui.S(Whole), Ui.S(windowHigh - 2 * Edge));
                tool.Arrange(windowHigh - 2 * Edge);
            }
            Stand();
        }

        // The texts of the pages that were opened, in the language of now
        void ToolWords()
        {
            foreach (ToolPage p in tools.Values) p.Words();
        }

        // The page of what is left ready came, or goes: what was typed in it counts from then on
        internal void AnswersChanged() { if (!busy) UpdateState(); }
        // Whether the image that is chosen takes it (null: it is not known yet)
        internal bool? TakesAnswers { get { return plan == null || !plan.Scanned ? (bool?)null : plan.Answers != null; } }

        // The drive that was chosen in the page of the tools
        internal DiskInfo ToolDrive
        {
            get
            {
                ToolPage p;
                return tools.TryGetValue(Page.Tools, out p) ? ((ToolsPage)p).Drive : null;
            }
        }

        // The image that is chosen, when it can be written; null: none is, or it is still being looked at
        internal ImagePlan ReadyImage(out string name, out bool signed)
        {
            signed = origin != null && origin.Result == Origin.Verified;
            name = imagePath == null ? "" : ImageTitle(imagePath);
            bool usable = plan != null && (imageState == "ok" || imageState == "unchecked") && (origin == null || origin.Result != Origin.NoMatch);
            return usable ? plan : null;
        }

        // The space for films (PageFilms.cs): whether one is wanted, and how many GB of the drive are for Hades then (0: what suits it)
        internal bool FilmsWanted;
        internal int FilmsHades;

        // The USB drive that is chosen, when it has room for one
        internal DiskInfo FilmsDrive
        {
            get
            {
                var disk = list.SelectedItem as DiskInfo;
                return Where == Place.Usb && disk != null && Films.Most(disk.Size) > 0 ? disk : null;
            }
        }

        // The bytes of that drive that are for Hades in an installation from scratch, with a space for films behind them; 0: it has none
        long FilmsOn()
        {
            DiskInfo d = FilmsWanted ? FilmsDrive : null;
            return d == null ? 0 : (FilmsHades > 0 ? Math.Min(FilmsHades, Films.Most(d.Size)) : Films.Offered(d.Size)) * (1L << 30);
        }

        DiskInfo repair;        // the drive that the page of the check sent to be updated, until the disks are read (ShowDisks)

        // The repair of a drive that has Hades is its update, with its questions: the same page, that drive, the same button
        internal void Repair(DiskInfo disk)
        {
            if (disk == null || busy) return;
            repair = disk;
            Go(Page.Install);
            RadioButton at = disk.Removable ? usb : inside;
            if (at.Checked) LoadDisks();
            else at.Checked = true; // (it reads the disks)
        }

        // From the page of this PC: the page that puts Hades on a USB drive
        internal void PrepareUsb()
        {
            usb.Checked = true;
            Go(Page.Install);
            list.Focus();
        }
    }
}
