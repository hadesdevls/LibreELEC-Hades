// LibreELEC Hades installer for Windows: the window (MainForm), what the tests press and look at (only in their program).
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Windows.Forms;

namespace Hades.Installer
{
    // What the tests press and look at
    sealed partial class MainForm
    {
        public void ShowInternal() { inside.Checked = true; }
        public void SelectFirst() { if (list.Items.Count > 0) list.SelectedIndex = 0; }
        public void ChooseWhole() { whole.Checked = true; }
        public void ChooseBeside() { beside.Checked = true; }
        public bool SelectDisk(DiskInfo disk)
        {
            for (int i = 0; i < list.Items.Count; ++i)
                if (((DiskInfo)list.Items[i]).SameAs(disk)) { list.SelectedIndex = i; return true; }
            return false;
        }
        // (for the screenshots) the window as it is while a disk is worked on, at that point of the progress; and back
        public void ShowWorking(int permille, bool removal = false, Overwrite over = null)
        {
            busy = true;
            overwriting = over;
            stages.Permille = permille;
            SetStages(removal);
            stopOver.Text = L.T("Stop overwriting");
            stopOver.Visible = over != null && over.CanStop;
            UpdateState();
            if (over != null) { Say(Overwrite.Line(over.Done, over.Total, 180e6)); return; }
            // (what Operations says: the stage and its own byte count)
            long total = 3000L << 20, part = permille < 600 ? (permille - 50) * total / 550 : (permille - 600) * total / 400;
            if (removal) { Say(""); return; }
            Say(Countdown.Line(permille < 600 ? L.F("Writing...  {0} of {1}", Words.Size(part), Words.Size(total))
                                              : L.F("Verifying...  {0} of {1}", Words.Size(part), Words.Size(total)), total - part, permille < 600 ? 48e6 : 210e6, permille < 600));
        }
        public void EndWorking()
        {
            busy = false;
            overwriting = null;
            stopOver.Visible = false;
            status = "";
            UpdateState();
        }
        // (for the screenshots) the page of the options, and back
        public void ShowOptions() { Go(Page.Options); }
        public void ShowInstall() { Go(Page.Install); }
        // (for the tests) whether a page was made, the image was read through, and which place of the bar is the one of now
        public bool WasOpened(Page p) { return tools.ContainsKey(p); }
        public bool ImageRead { get { return plan != null && plan.Scanned; } }
        public bool InstallIsHere { get { return railInstall.Here && !railTools.Here; } }
        // (for the tests) "Look again", or the button of the page of a tool that reads
        public void LookAgain() { tool.Shown(); }
        public Control ToolShown { get { return tool; } }
        public WorkList WorkShown { get { return stages; } }
        public string PanelSaid { get { return heroTitle + " | " + string.Join(" | ", heroLines.ConvertAll(l => l.Text).ToArray()); } }
        public bool ChooseInTools(DiskInfo disk) { return tool is ToolsPage && ((ToolsPage)tool).Choose(disk); }
        // (for the tests) the button with those words, in the page of the tool; false: it is not there, or not to be pressed
        public bool PressInTool(string words) { return Press(tool, words); }
        internal static bool Press(Control of, string words)
        {
            foreach (Control c in of.Controls)
            {
                var b = c as Button;
                if (b != null && b.Text == words && b.Visible && b.Enabled) { b.PerformClick(); return true; }
                if (Press(c, words)) return true;
            }
            return false;
        }
        // (for the tests) a device that came or went, and a display of another scale, as the window takes them from Windows
        public void DevicesChangedForTest() { DevicesChanged(); }
        public void ScaleChangedForTest(float scale) { ScaleChanged(scale); }
        // whether all that is on show is the panel of "done" and the bar at the side; whether something waits for the panel to go;
        // how many times the list of disks was made; where the panel and its button are
        public bool OnlyDoneShows
        {
            get
            {
                foreach (Control c in Controls)
                    if (c != donePanel && c != rail && c.Visible) return false;
                return donePanel.Visible && close.Visible;
            }
        }
        public int DisksLoaded { get { return disksLoaded; } }
        public Rectangle DoneBounds { get { return donePanel.Bounds; } }
        public Rectangle CloseBounds { get { return donePanel.RectangleToClient(close.RectangleToScreen(close.ClientRectangle)); } }
        public bool ListShows { get { return list.Visible && list.Items.Count > 0; } }
        public bool GoReady { get { return go.Enabled; } }
        public string GoText { get { return go.Text; } }
        public string UpdateText { get { return updates ? update.Text : ""; } }
        // the partition that gives the room, and how much of it is for Hades: the controls themselves
        public Choice VolumeControl { get { return volume; } }
        public Amount SizeControl { get { return size; } }
#if HADES_TESTS
        public void PressGo() { go.PerformClick(); }
        public void PressUpdate() { update.PerformClick(); }
#endif
        // the box of the diagnostics: what it shows, whether it can be set, and a click of the user on it
        public bool DiagnosticsTicked { get { return diagnostics.Checked; } }
        public bool DiagnosticsCanBeSet { get { return diagnostics.Enabled; } }
        public void ClickDiagnostics()
        {
            // what a click of the mouse does: the box changes and then its Click is raised (a box that is
            // off takes no click)
            if (diagnostics.Enabled) InvokeOnClick(diagnostics, EventArgs.Empty);
            UpdateState();
        }
        public void ChooseImageForTest(string path) { SetImage(path); LoadDisks(); }
        public bool SwitchKnown { get { return plan != null && plan.SwitchOffset >= 0; } }
        public bool SwitchAlways { get { return plan != null && plan.SwitchOn; } }
        public string DiagnosticsText { get { return diagnostics.Detail; } }
        // what "Good to know" says of the boot menu of an image
        public string MenuText(bool saysVersion, bool hides)
        {
            ImagePlan was = plan;
            plan = new ImagePlan { SaysVersion = saysVersion, HidesOtherDisks = hides };
            try { return GoodToKnow(Place.Usb); }
            finally { plan = was; }
        }
        public DiskInfo FirstOffered() { return list.Items.Count > 0 ? (DiskInfo)list.Items[0] : null; }
        public List<DiskInfo> ExcludedDisks { get { return excluded; } }
        public int Offered { get { return list.Items.Count; } }
        public bool Scanning { get { return scanning || imageState == "checking" || (plan != null && plan.SecureState == 0); } }
        // the box of Secure Boot: what it shows, whether it can be set, its text, and a click of the user on it (the explanation is answered by
        // SecureAnswer)
        public bool SecureTicked { get { return secureBox.Checked; } }
        public bool SecureCanBeSet { get { return secureBox.Enabled; } }
        public string SecureText { get { return secureBox.Detail; } }
        public static string SecureOffForTest { get { return SecureOff; } }
        public string NoticeText { get { return hero.AccessibleName; } }
        public bool SecureKnown { get { return plan != null && plan.SecureState == 1; } }
        public void ClickSecure()
        {
            if (secureBox.Enabled) InvokeOnClick(secureBox, EventArgs.Empty);
            UpdateState();
        }
        public bool UpdateReady { get { return updates && update.Enabled; } }
        // "Restart into Hades": in the bar at the left and in the last page
        public bool RestartOffered { get { return railRestart.Visible && railRestart.Enabled; } }
        public bool DoneRestartOffered { get { return donePanel.Visible && doneRestart.Visible && doneRestart.Enabled; } }
        public string StatusText { get { return status; } }
        // what is in the place of the list when it is empty; and what is said on a PC that starts by BIOS, with the internal disks off
        public string EmptyText { get { return empty.Text; } }
        public string HintText { get { return hint.Visible ? hint.Text : ""; } }
        public bool InsideOff { get { return !inside.Enabled; } }
    }
}
