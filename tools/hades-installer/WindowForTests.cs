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
        public void ShowWorking(int permille, bool removal = false)
        {
            busy = true;
            showSteps = true;
            stages.Permille = permille;
            SetStages(removal);
            bar.Value = permille;
            UpdateState();
            // (what Operations says: the stage and its own byte count, as the step that is marked)
            long total = 3000L << 20, part = permille < 600 ? (permille - 50) * total / 550 : (permille - 600) * total / 400;
            if (removal) { status.Text = stages.Stages[stages.Stage]; return; }
            status.Text = permille < 600 ? L.F("Writing...  {0} of {1}", Words.Size(part), Words.Size(total))
                                         : L.F("Verifying...  {0} of {1}", Words.Size(part), Words.Size(total));
        }
        public void EndWorking()
        {
            busy = false;
            showSteps = false;
            bar.Value = 0;
            UpdateState();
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
                    if (c != donePanel && c != header && c.Visible) return false;
                return donePanel.Visible && close.Visible;
            }
        }
        public int DisksLoaded { get { return disksLoaded; } }
        public Rectangle DoneBounds { get { return donePanel.Bounds; } }
        public Rectangle CloseBounds { get { return close.Bounds; } }
        public bool ListShows { get { return listFrame.Visible && list.Items.Count > 0; } }
        public bool GoReady { get { return go.Enabled; } }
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
        public string DiagnosticsText { get { return diagnostics.Text; } }
        public DiskInfo FirstOffered() { return list.Items.Count > 0 ? (DiskInfo)list.Items[0] : null; }
        public List<DiskInfo> ExcludedDisks { get { return excluded; } }
        public int Offered { get { return list.Items.Count; } }
        public bool Scanning { get { return scanning || imageState == "checking" || (plan != null && plan.SecureState == 0); } }
        // the box of Secure Boot: what it shows, whether it can be set, its text, and a click of the user on it (the explanation is answered by
        // SecureAnswer)
        public bool SecureTicked { get { return secureBox.Checked; } }
        public bool SecureCanBeSet { get { return secureBox.Enabled; } }
        public string SecureText { get { return secureBox.Text; } }
        public string NoticeText { get { return notice.Text; } }
        public bool SecureKnown { get { return plan != null && plan.SecureState == 1; } }
        public void ClickSecure()
        {
            if (secureBox.Enabled) InvokeOnClick(secureBox, EventArgs.Empty);
            UpdateState();
        }
        public bool UpdateReady { get { return update.Visible && update.Enabled; } }
        // "Restart into LibreELEC Hades" next to the chosen drive and in the last panel: whether it is on show and can be pressed, whether it
        // lies on the notice, and what its boxes for a shortcut show
        public bool RestartOffered { get { return restartRow.Visible && restartButton.Visible && restartButton.Enabled; } }
        public bool RestartInNotice
        {
            get { return notice.Visible && restartRow.Parent == notice && notice.ClientRectangle.Contains(restartRow.Bounds); }
        }
        public bool DoneRestartOffered { get { return donePanel.Visible && doneRestart.Visible && doneRestart.Enabled; } }
        public bool ShortcutBoxesTicked { get { return restartShortcut.Checked || doneShortcut.Checked; } }
        public string StatusText { get { return status.Text; } }
    }
}
