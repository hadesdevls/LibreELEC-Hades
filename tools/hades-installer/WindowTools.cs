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

        // The drive that was chosen in the page of the tools
        internal DiskInfo ToolDrive
        {
            get
            {
                ToolPage p;
                return tools.TryGetValue(Page.Tools, out p) ? ((ToolsPage)p).Drive : null;
            }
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
