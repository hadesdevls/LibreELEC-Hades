// LibreELEC Hades installer for Windows: the window.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Text;
using System.Windows.Forms;

namespace Hades.Installer
{
    sealed class VolumeChoice
    {
        public PartitionInfo Partition;
        public VolumeInfo Volume;
        public long Spare = -1; // what it can give; -1: not asked yet, 0: nothing
        public string Problem;

        public override string ToString()
        {
            string free = Words.Size(Volume.Size - Volume.Used);
            return Volume.Label.Length > 0 ? L.F("{0}: \"{1}\" ({2} free)", Partition.Letter, Volume.Label, free)
                                           : L.F("{0}: ({1} free)", Partition.Letter, free);
        }
    }

    // What the window shows, one at a time next to the bar at the left; from Tools on, the pages of WindowTools.cs
    enum Page { Install, Options, Work, Done, Tools, Look, Check, Diag, Copy, Move, Key, Back, Setup, Films }

    sealed partial class MainForm : Form
    {
        // What Hades sees of the other disks when it is inside the PC: the last line of the two texts below.
        // It depends on the image (ImagePlan.HidesOtherDisks), which is known once the image has been read
        // through: until then, nothing is said. beside: Hades shares its disk with partitions of the user.
        static string OtherDisksText(ImagePlan plan, bool beside)
        {
            if (plan == null || !plan.Scanned) return "";
            if (!plan.HidesOtherDisks)
                return "\r\n•  " + L.T("Installed inside the PC, Hades sees the other disks read-only. From a USB drive it does not see them.");
            return "\r\n•  " + (beside
                ? L.T("Inside the PC, Hades cannot see the other NVMe/SATA disks, and does not open your partitions on this one.")
                : L.T("Inside the PC, Hades cannot see the other NVMe/SATA disks, as from USB; an entry of its menu shows them."));
        }

        static string BesideText(ImagePlan plan)
        {
            return "✔  " + L.T("Nothing is erased: Windows shrinks a partition of that disk and Hades uses the space that frees up.") +
                   "\r\n✔  " + L.T("It can be undone: \"Remove LibreELEC Hades\" gives the space back to that partition.") +
                   "\r\n✘  " + L.T("That disk loses the space you give it. Shrinking can take a while, and Windows decides how much is possible.") +
                   "\r\n✘  " + L.T("Back up what matters first: changing partitions carries some risk (a power cut, for instance).") +
                   OtherDisksText(plan, true);
        }

        static string WholeText(ImagePlan plan)
        {
            return "✔  " + L.T("The simplest and most robust way: the whole disk is for Hades.") +
                   "\r\n✘  " + L.T("Everything on that disk is ERASED, and there is no way back.") +
                   "\r\n•  " + L.T("To undo it, \"Remove LibreELEC Hades\" leaves the disk empty and ready for Windows.") +
                   OtherDisksText(plan, false);
        }

        Page page = Page.Install;

        readonly Panel rail = new Panel();               // the bar at the left: the mark, the places, the restart and the language
        readonly RailButton railInstall = new RailButton(), railTools = new RailButton(), railRestart = new RailButton(), railLanguage = new RailButton();
        bool shortcutWanted;     // whether the person asked for a shortcut on the desktop (the question of the restart starts so)

        // installing and updating: the image, the drives, what is asked of the one that is chosen ...
        readonly Panel installPage = new Panel();
        readonly Say title = new Say();
        readonly Box imageBox = new Box();
        readonly Say imageName = new Say(), imageLabel = new Say();
        readonly PillButton imageButton = new PillButton();
        readonly PillButton download = new PillButton();   // "Download...": DownloadForm, the only use of the network
        readonly Box driveBox = new Box();
        readonly Say where = new Say();
        readonly Segments places = new Segments();
        readonly Segment usb = new Segment();
        readonly Segment inside = new Segment();
        readonly DriveList list = new DriveList();
        readonly Say empty = new Say();                  // in the place of the list when there is nothing in it
        readonly ThemedRadio beside = new ThemedRadio();
        readonly ThemedRadio whole = new ThemedRadio();
        readonly Choice volume = new Choice();           // which partition gives the room (VolumeChoice), and how much of it is for Hades
        ComboBox volumeBox { get { return volume.Box; } }
        readonly Amount size = new Amount("GB");
        readonly Say hint = new Say();                   // why there is only one place to choose (a PC that starts by BIOS)
        readonly LinkLabel missing = new LinkLabel(), details = new LinkLabel(), remove = new LinkLabel();
        readonly PillButton refresh = new PillButton();
        readonly RowButton moreOptions = new RowButton();
        // ... its options ...
        readonly Panel optionsPage = new Panel();
        readonly PillButton back = new PillButton();
        readonly Say optionsTitle = new Say();
        readonly Box optionsBox = new Box();
        readonly ThemedCheck diagnostics = new ThemedCheck();
        readonly ThemedCheck secureBox = new ThemedCheck();
        readonly RowButton ready = new RowButton();      // what the first start finds answered (PageSetup.cs)
        internal readonly Setup Answers = new Setup();
        readonly RowButton films = new RowButton();      // part of a USB drive for films (PageFilms.cs)
        // ... and at the right, on black, what is going to happen, with the buttons that do it
        readonly Hero hero = new Hero();
        readonly PillButton go = new PillButton();
        readonly PillButton update = new PillButton();
        string status = "";      // why it cannot be done yet, or what came of it: said there too, above the buttons
        string heroTitle = "";
        bool updates;            // the button of the update is there: the chosen drive has Hades
        List<HeroLine> heroLines = new List<HeroLine>();

        readonly Panel donePanel = new Panel();
        readonly Hero doneHero = new Hero();
        readonly PillButton close = new PillButton();
        readonly PillButton doneRestart = new PillButton();
        readonly WorkList stages = new WorkList();       // the whole page while a disk is worked on
        readonly PillButton stopOver = new PillButton(); // ... with the button that ends the overwriting before its time
        readonly ToolTip tips = new ToolTip();
        // The panel of "done" is on show. Then what is behind it is not made again, neither for a device that comes or goes
        // nor for a display of another scale: UpdateState would put back what the panel hides, and the keyboard would reach
        // it behind the panel. What was skipped is done when the panel goes (HideDone).
        bool done, doneSkippedDevices, doneSkippedState;
        readonly List<Control> doneHid = new List<Control>();   // what ShowDone hid, to put back
        int reading;             // how many readings of the disks are under way (ReadDisks); what the last one that ended knew:
        Keep keep = new Keep();
        List<string> guarded = new List<string>();
        VolumeChoice measuring;  // the partition whose room is being worked out
        int disksLoaded;         // (for the tests) how many times the list of disks was made
        readonly Timer deviceTimer = new Timer();
        readonly Stopwatch clock = new Stopwatch();
        Icon bigIcon;

        string imagePath;
        ImagePlan plan;          // of imagePath; scanned once an internal disk is wanted
        // "", "checking", "ok", "unchecked", or why it cannot be used: "none" (there is no image), "damaged" (its
        // hash is another), "unreadable" or "unusable" (with imageDetail)
        string imageState = "";
        string imageDetail;      // what the system or the engine said, in the language that was in use then
        OriginCheck origin;      // of imagePath: what its signed list (SHA256SUMS and SHA256SUMS.sig next to it) says; null until known
        bool scanning;
        List<DiskInfo> excluded = new List<DiskInfo>();
        bool busy;
        int wordings;            // how many times the language was changed
        bool rewording;          // the volumes are being named in the other language: none was chosen anew
        bool diskDiagnostics;    // the Hades of the chosen disk has its diagnostics on
        bool? diagnosticsAsked;  // what the user set the box of the diagnostics to; null: not touched, it follows the disk
        bool diskSecure;         // the Hades of the chosen disk has its certificate of Secure Boot (HADES-SB.CER on its system partition)
        bool diskKeyInTpm;       // ... and the TPM of the computer keeps the key of it
        bool? secureAsked;       // what the user set the box of Secure Boot to; null: not touched, it follows the disk
        SbJob doneSecure;        // what the last panel says of Secure Boot (null: it was not asked for)
        bool doneSetup;          // whether it was written with answers for its first start
        bool doneFilms;          // ... and with a space for films
        Mover.Result doneMoved;  // what came of moving it there; null: it was not moved
        DiskInfo doneDisk;       // what the last panel says (ShowDone), to say it in the other language
        Place donePlace;
        bool doneUpdated;
        Pace donePace;          // how fast the drive was while it was written
        DiagKeep doneDiag;       // what became of the folder hades-diag in that update (null: not an update)

        // Whether this PC starts by UEFI: an internal disk needs it
        internal static bool Uefi { get { return Test != null ? !Test.Bios : Native.Uefi; } }

        Place Where { get { return inside.Checked ? Place.Internal : Place.Usb; } }

        public MainForm(string image)
        {
            if (!Ui.FixedScale) Ui.Scale = Ui.Fitted(Ui.SystemScale(), Screen.FromPoint(Cursor.Position).WorkingArea);
            Ui.Apply();
            Mirror.Turn(this);
            hero.Prepare(Ui.S(Side), Ui.S(windowHigh - 2 * Edge));
            AutoScaleMode = AutoScaleMode.None;
            FormBorderStyle = FormBorderStyle.FixedSingle;
            MaximizeBox = false;
            StartPosition = FormStartPosition.CenterScreen;
            Icon = Ui.AppIcon(true);

            rail.Paint += PaintRail;
            railInstall.Sign = "install";
            railInstall.Click += delegate { Go(Page.Install); };
            railTools.Sign = "tools";
            railTools.Click += delegate { Go(Page.Tools); };
            railRestart.Sign = "restart";
            railRestart.Click += delegate { AskRestart(); };
            railLanguage.Sign = "globe";
            railLanguage.Click += delegate { ShowLanguages(); };
            rail.Controls.AddRange(new Control[] { railInstall, railTools, railRestart, railLanguage });

            imageBox.Paint += PaintImage;
            download.Click += delegate { if (ChooseDownload()) LoadDisks(); };
            imageButton.Click += delegate { ChooseImage(); };
            imageBox.Controls.AddRange(new Control[] { imageName, imageLabel, download, imageButton });

            usb.Sign = "usb";
            inside.Sign = "disk";
            usb.Checked = true;
            usb.CheckedChanged += delegate { if (usb.Checked) PlaceChanged(); };
            inside.CheckedChanged += delegate { if (inside.Checked) PlaceChanged(); };
            places.Controls.AddRange(new Control[] { usb, inside });

            list.SelectedIndexChanged += delegate { DiskChanged(); };
            missing.LinkClicked += delegate { ShowExcluded(); };
            refresh.Click += delegate { LoadDisks(); };
            refresh.Sign = "refresh";
            details.LinkClicked += delegate { ShowDetails(); };
            remove.LinkClicked += delegate { StartRemove(list.SelectedItem as DiskInfo, Where); };

            beside.Checked = true;
            beside.CheckedChanged += delegate { if (beside.Checked) UpdateState(); };
            whole.CheckedChanged += delegate { if (whole.Checked) UpdateState(); };
            volume.Chosen = VolumeChanged;
            size.Range(9, 9, 9);
            size.Changed = UpdateState;
            driveBox.Controls.AddRange(new Control[] { where, places, list, empty, beside, whole, volume, size, hint, missing, details, remove, refresh });
            moreOptions.Click += delegate { Go(Page.Options); };
            installPage.Controls.AddRange(new Control[] { title, imageBox, driveBox, moreOptions });

            back.Sign = "back";
            back.Click += delegate { Go(Page.Install); moreOptions.Focus(); };
            // (for every way of installing and for an update)
            // (a click or the space bar, not a change that this program makes)
            diagnostics.Click += delegate { diagnosticsAsked = diagnostics.Checked; UpdateState(); };
            secureBox.Click += delegate { SecureClicked(); };
            optionsBox.Controls.AddRange(new Control[] { secureBox, diagnostics });
            ready.Sign = "ready";
            ready.Click += delegate { Go(Page.Setup); };
            films.Sign = "film";
            films.Click += delegate { Go(Page.Films); };
            optionsPage.Controls.AddRange(new Control[] { back, optionsTitle, ready, films, optionsBox });

            go.Click += delegate { if (Missing) DownloadAnd(Next.Install); else Start(); };
            go.OnBlack = true;
            update.OnBlack = true;
            update.Visible = false;
            update.Click += delegate { if (Missing) DownloadAnd(Next.Update); else StartUpdate(); };
            hero.Controls.AddRange(new Control[] { update, go });

            close.Click += delegate { Close(); };
            close.OnBlack = true;
            doneRestart.Click += delegate { AskRestart(); };
            doneRestart.Sign = "restart";
            doneHero.Controls.Add(close);
            donePanel.Controls.Add(doneHero);

            stopOver.OnBlack = stopOver.Outline = true;
            stopOver.Visible = false;
            stopOver.Click += delegate
            {
                if (overwriting != null) overwriting.Stop();
                stopOver.Visible = false;
            };
            stages.Controls.Add(stopOver);
            Controls.AddRange(new Control[] { installPage, optionsPage, hero, stages, donePanel, rail });
            // the bar is the last stop of the Tab key: the keyboard starts at what is asked
            rail.TabIndex = Controls.Count;
            ShowPage();

            deviceTimer.Interval = 1200;
            deviceTimer.Tick += delegate { deviceTimer.Stop(); DevicesChanged(); };

            if (!Uefi) inside.Enabled = false;
            LayoutAll();
            SetTexts();
            SetImage(image);
            made = true;
            LoadDisks(); // (which says what is known, and lays the window out)
        }

        // Another page, from the bar at the left or from a button of this one (not while a disk is worked on: the page of the work stays)
        internal void Go(Page to)
        {
            if (busy || tool != null && tool.Working) return;
            if (done) HideDone();
            page = to;
            ShowPage();
            if (tool != null) tool.First.Focus();
            else Flow(); // (it was not laid out while another page was on show)
            if (to == Page.Options) back.Focus();
        }

        // What is on show, by the page
        void ShowPage()
        {
            Page now = busy ? Page.Work : done ? Page.Done : page;
            installPage.Visible = now == Page.Install;
            optionsPage.Visible = now == Page.Options;
            hero.Visible = now == Page.Install || now == Page.Options;
            bool starts = now == Page.Work && !stages.Visible;
            stages.Visible = now == Page.Work;
            if (starts && IsHandleCreated) stages.Focus();
            donePanel.Visible = now == Page.Done;
            ShowTool(now);
            railTools.Here = tool != null && now != Page.Setup && now != Page.Films;
            railInstall.Here = !railTools.Here;
        }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            Ui.DarkTitleBar(Handle);
            if (!Ui.FixedScale)
            {
                float now = Ui.Fitted(Ui.WindowScale(Handle), Screen.FromHandle(Handle).WorkingArea);
                if (Math.Abs(now - Ui.Scale) > 0.001f) ScaleChanged(now);
            }
            // the icon of the taskbar and of Alt+Tab, at its own size
            if (bigIcon != null) bigIcon.Dispose(); // (Windows made the window again, in another direction)
            bigIcon = Ui.AppIcon(false);
            if (bigIcon != null) SendMessage(Handle, 0x0080, (IntPtr)1, bigIcon.Handle);
        }

        [System.Runtime.InteropServices.DllImport("user32.dll")]
        static extern IntPtr SendMessage(IntPtr hwnd, int msg, IntPtr wparam, IntPtr lparam);

        // The texts that do not depend on what is chosen, in the language of now. (UpdateState sets the rest.)
        void SetTexts()
        {
            windowHigh = WindowHeight; // (as tall as the texts of this language make it: Flow, BuildDone)
            Text = L.T("LibreELEC Hades Installer");
            railInstall.Text = L.T("Install");
            railTools.Text = L.T("Tools");
            railRestart.Text = L.T("Restart into Hades");
            railLanguage.Text = L.Names[Array.IndexOf(L.Codes, L.Language)]; // (in its own language, as in the list that it opens)
            // Translators: said by a screen reader of the button that names the language in use and opens the list of the languages
            railLanguage.AccessibleName = railLanguage.Text + ", " + L.T("change the language");
            doneRestart.Text = L.T("Restart into Hades");
            title.Text = L.T("Install or update Hades");
            download.Text = L.T("Download...");
            where.Text = L.T("Where do you want it?");
            usb.Text = "USB";
            // Translators: the disks inside the PC, as one of the two places to put Hades; the other one is "USB"
            inside.Text = L.T("Internal disk");
            list.AccessibleName = where.Text;
            refresh.AccessibleName = L.T("Refresh list");
            tips.SetToolTip(refresh, refresh.AccessibleName);
            beside.Text = L.T("Make room on the disk");
            beside.Detail = L.T("Nothing is erased");
            whole.Text = L.T("Use the whole disk");
            whole.Detail = L.T("Everything on it is erased");
            volume.Words(L.T("Partition to shrink:"));
            // Translators: the second and the third are said by a screen reader of the two buttons that change that number, "-" and "+"
            size.Words(L.T("Space for Hades:"), L.T("Less space for Hades"), L.T("More space for Hades"));
            hint.Text = L.T("This PC starts in legacy mode (BIOS): here Hades goes on a USB drive.");
            details.Text = L.T("What this means");
            remove.Text = L.T("Remove LibreELEC Hades...");
            moreOptions.Text = optionsTitle.Text = L.T("More options");
            back.AccessibleName = L.T("Back");
            tips.SetToolTip(back, back.AccessibleName);
            ready.Text = L.T("Leave it ready");
            films.Text = L.T("Space for films");
            secureBox.Text = L.T("Start with Secure Boot");
            diagnostics.Text = L.T("Save diagnostics");
            close.Text = L.T("Close");
            ToolWords();
        }

        // The list of the languages, each by its name in its own language, under the link that names the one in use
        void ShowLanguages()
        {
            if (busy) return; // (the button is off then: what is done to a disk says all its steps in one language)
            if (languages != null) languages.Dispose();
            languages = LanguageMenu();
            languages.Show(railLanguage, new Point(Mirror.On ? 0 : railLanguage.Width, railLanguage.Height),
                           Mirror.On ? ToolStripDropDownDirection.AboveLeft : ToolStripDropDownDirection.AboveRight);
        }

        ContextMenuStrip languages;

        // (made apart, for the tests)
        public ContextMenuStrip LanguageMenu()
        {
            var menu = new ContextMenuStrip();
            menu.Renderer = new ToolStripProfessionalRenderer(new Ui.MenuColors());
            menu.BackColor = Ui.Surface;
            menu.Font = Ui.Plain(16f); // (the names are in every alphabet)
            menu.ShowImageMargin = false;
            menu.ShowCheckMargin = true;
            menu.RightToLeft = Mirror.On ? RightToLeft.Yes : RightToLeft.No;
            for (int i = 0; i < L.Codes.Length; ++i)
            {
                string code = L.Codes[i];
                var item = new ToolStripMenuItem(L.Names[i]);
                item.ForeColor = Ui.Text;
                item.Checked = code == L.Language;
                item.Click += delegate { SwitchLanguage(code); };
                menu.Items.Add(item);
            }
            return menu;
        }

        // Another language: every text of the window again. What was kept as a text is made again.
        public void SwitchLanguage(string code)
        {
            if (busy || code == L.Language) return;
            bool turned = Mirror.On;
            L.Language = code;
            ++wordings;
            SetTexts();
            if (Mirror.On != turned)
            {
                Mirror.Turn(this);
                LayoutAll();
            }
            // why each disk that is not offered is not
            foreach (DiskInfo d in excluded)
                d.Excluded = Disks.Classify(d, Where, plan == null ? 0 : plan.Size, keep, guarded) ?? d.Excluded;
            if (done)
            {
                doneSkippedState = true;
                BuildDone();
                return;
            }
            list.Invalidate();
            // the volumes: their names in the list; and why one can give nothing is asked again
            var choice = volumeBox.SelectedItem as VolumeChoice;
            rewording = true;
            for (int i = 0; i < volumeBox.Items.Count; ++i)
            {
                var c = (VolumeChoice)volumeBox.Items[i];
                if (c.Problem != null)
                {
                    c.Problem = null;
                    c.Spare = -1;
                }
                volumeBox.Items[i] = c;
            }
            rewording = false;
            // what the engine said of an image that cannot be used: it looks at the image again
            if (imageState == "unusable")
            {
                SetImage(imagePath);
                DiskChanged();
            }
            else if (choice != null && choice.Spare < 0) VolumeChanged();
            else UpdateState();
        }

        protected override void WndProc(ref Message m)
        {
            if (m.Msg == 0x02E0 && !Ui.FixedScale) // WM_DPICHANGED: the window is now on a display of another scale
            {
                float now = Ui.Fitted((m.WParam.ToInt64() & 0xFFFF) / 96f, Screen.FromHandle(Handle).WorkingArea);
                if (Math.Abs(now - Ui.Scale) > 0.001f)
                {
                    ScaleChanged(now);
                    // (where Windows suggests that it goes: its left and top)
                    int left = System.Runtime.InteropServices.Marshal.ReadInt32(m.LParam, 0);
                    int top = System.Runtime.InteropServices.Marshal.ReadInt32(m.LParam, 4);
                    Location = new Point(left, top);
                }
                m.Result = IntPtr.Zero;
                return;
            }
            base.WndProc(ref m);
            // WM_SETTINGCHANGE, WM_SYSCOLORCHANGE: Windows went to its dark or its light mode, or to or from high contrast
            if ((m.Msg == 0x001A || m.Msg == 0x0015) && !Ui.FixedScale) LookChanged();
            if (m.Msg == 0x0219 && !busy) // a device came or went
            {
                deviceTimer.Stop();
                deviceTimer.Start();
            }
        }

        // A device came or went (WM_DEVICECHANGE, a moment later: deviceTimer): the list of disks again. Not while a disk is
        // worked on; and while the panel of "done" is on show, only once it is gone (see done).
        void DevicesChanged()
        {
            if (busy) return;
            if (done) { doneSkippedDevices = true; return; }
            LoadDisks();
            if (tool != null) tool.Devices();
        }

        // The window on a display of another scale (WM_DPICHANGED, or a handle made on one): everything is laid out again,
        // the panel of "done" too (LayoutAll makes it again); what is behind that panel waits until it is gone.
        void ScaleChanged(float now)
        {
            Ui.Scale = now;
            LayoutAll();
            if (done) doneSkippedState = true;
            else UpdateState();
            list.Invalidate();
        }

        void LookChanged()
        {
            bool dark = Ui.WindowsIsDark(), contrast = SystemInformation.HighContrast;
            if (!IsHandleCreated || (dark == Ui.Dark && contrast == Ui.Contrast && !contrast)) return;
            Ui.Dark = dark;
            Ui.Apply();
            Ui.DarkTitleBar(Handle);
            ScaleChanged(Ui.Scale);
            Invalidate(true);
        }

        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            if (busy || tool != null && tool.Working)
            {
                Note.Show(this, Text, L.T("The disk is being worked on. Wait until it finishes: if it is interrupted, the disk is left half done."));
                e.Cancel = true;
            }
            base.OnFormClosing(e);
        }

        public static string FindImage(string directory)
        {
            string best = null;
            foreach (string pattern in new[] { "*.img.gz", "*.img" })
            {
                foreach (string f in Directory.GetFiles(directory, pattern))
                    if (best == null || File.GetLastWriteTimeUtc(f) > File.GetLastWriteTimeUtc(best)) best = f;
                if (best != null) break;
            }
            return best;
        }

        // An image downloaded from the releases of LibreELEC Hades (DownloadForm), with the signed list that vouches for it next to it.
        // atOnce: the newest one, without choosing. Whether there is one now.
        bool ChooseDownload(bool atOnce = false)
        {
            if (busy) return false;
            using (DownloadForm form = Test != null && Test.Download != null ? Test.Download(atOnce) : new DownloadForm(atOnce))
            {
                form.Have = imagePath;
                if (form.ShowDialog(this) != DialogResult.OK || form.ImagePath == null) return false;
                SetImage(form.ImagePath);
                return true;
            }
        }

        // There is no image next to the program: its main button downloads it first
        bool Missing { get { return imageState == "none"; } }

        // "Download and install", "Download and update": the download, and then what the button would have done with the image there, on the
        // drive that was chosen when it was pressed. What comes down is looked at as any other image, and the question about that drive
        // comes as always (GoOn). With no drive chosen, or where the space for Hades has still to be chosen, the window waits for that.
        void DownloadAnd(Next then)
        {
            var disk = list.SelectedItem as DiskInfo;
            if (!ChooseDownload(true)) return;
            if (disk != null) { next = then; nextDisk = disk; }
            LoadDisks();
            if (disk == null) list.Focus();
        }

        // What comes once the image that was downloaded has been looked at, and on which drive. It is forgotten when something else was
        // chosen meanwhile, or another window is open.
        enum Next { Nothing, Install, Update }
        Next next;
        DiskInfo nextDisk;

        // The step after a download, when all that it needs is known. waiting: something is still being looked at
        void GoOn(bool waiting)
        {
            if (next == Next.Nothing) return;
            var disk = list.SelectedItem as DiskInfo;
            bool same = !busy && !done && page == Page.Install && CanFocus && disk != null && disk.SameAs(nextDisk) &&
                        (next == Next.Update ? updates : !updates && (Where == Place.Usb || whole.Checked));
            if (same && waiting) return;
            bool updating = next == Next.Update;
            next = Next.Nothing;
            if (same && (updating ? update : go).Enabled) BeginInvoke(updating ? (Action)StartUpdate : Start);
        }

        void ChooseImage()
        {
            using (var dialog = new OpenFileDialog())
            {
                dialog.Title = L.T("LibreELEC Hades image");
                dialog.Filter = dialog.Title + " (*.img.gz; *.img)|*.img.gz;*.img";
                if (imagePath != null) dialog.InitialDirectory = Path.GetDirectoryName(imagePath);
                if (dialog.ShowDialog(this) != DialogResult.OK) return;
                SetImage(dialog.FileName);
                LoadDisks();
            }
        }

        void SetImage(string path)
        {
            next = Next.Nothing;
            imagePath = path;
            plan = null;
            imageState = "";
            imageDetail = null;
            origin = null;
            // the file that was chosen before is let go; this one is held from now on, so that what is checked of it is what is
            // written (ImageFile)
            ImageFile.Release();
            if (path == null)
            {
                imageState = "none";
                UpdateState();
                return;
            }
            try
            {
                ImageFile.Hold(path);
                plan = Engine.Plan(path, false, null, null);
            }
            catch (Exception e) { imageState = "unusable"; imageDetail = e.Message; UpdateState(); return; }
            // whether the image can start with Secure Boot (shim and MokManager in /secureboot): it takes the reading of the image up to
            // that folder, so it is done meanwhile, and the box of Secure Boot waits for it
            ImagePlan probed = plan;
            var probe = new BackgroundWorker();
            probe.DoWork += delegate { Engine.ProbeSecureBoot(probed); };
            probe.RunWorkerCompleted += delegate { if (plan == probed || (plan != null && plan.Path == probed.Path)) UpdateState(); };
            probe.RunWorkerAsync();
            // Whether it arrived complete (its .sha256 file) and whether it is the image that LibreELEC Hades published (since
            // 1.2.3: SHA256SUMS signed with the keys of the update channel, and SHA256SUMS.sig, next to it). Both need its
            // SHA-256, worked out once; with neither file next to it there is nothing to compare it with.
            string expected = Engine.ExpectedHash(path);
            if (expected == null && !Release.Present(path))
            {
                origin = Release.Check(path, null, Release.PublisherKeys());
                imageState = "unchecked";
                Log.Line("image " + path + ": no .sha256; signature: " + origin.Result + ": " + origin.Why);
                UpdateState();
                if (Where == Place.Internal) Scan();
                return;
            }
            imageState = "checking";
            UpdateState();
            var check = new BackgroundWorker();
            check.DoWork += delegate(object s, DoWorkEventArgs e)
            {
                string hash = Engine.FileHash(path, null, null);
                e.Result = new object[] { hash, Release.Check(path, hash, Release.PublisherKeys()) };
            };
            check.RunWorkerCompleted += delegate(object s, RunWorkerCompletedEventArgs e)
            {
                if (path != imagePath) return;
                string hash = e.Error != null ? null : (string)((object[])e.Result)[0];
                origin = e.Error != null ? null : (OriginCheck)((object[])e.Result)[1];
                // (without a .sha256 file, a signed list that has its SHA-256 says that it arrived complete as well)
                imageState = e.Error != null ? "unreadable"
                           : expected != null ? (hash == expected ? "ok" : "damaged")
                           : origin.Result == Origin.Verified ? "ok" : "unchecked";
                imageDetail = e.Error != null ? e.Error.Message : null;
                Log.Line("image " + path + ": " + imageState + (imageDetail != null ? ": " + imageDetail : "") +
                         (origin != null ? "; signature: " + origin.Result + ": " + origin.Why : ""));
                UpdateState();
                if (Where == Place.Internal) Scan();
            };
            check.RunWorkerAsync();
        }

        // An install on an internal disk changes the boot menus of the image: where they are is found by
        // reading the image through once.
        void Scan()
        {
            if (plan == null || plan.Scanned || scanning) return;
            string path = imagePath;
            int wording = wordings;
            scanning = true;
            UpdateState();
            var scan = new BackgroundWorker();
            scan.DoWork += delegate(object s, DoWorkEventArgs e) { e.Result = Engine.Plan(path, true, null, null); };
            scan.RunWorkerCompleted += delegate(object s, RunWorkerCompletedEventArgs e)
            {
                scanning = false;
                if (path != imagePath) return;
                if (e.Error != null && wording != wordings && plan != null)
                {
                    Scan(); // the language changed meanwhile, and what went wrong is said in the one of before: once more
                    return;
                }
                if (e.Error != null)
                {
                    imageState = "unusable";
                    imageDetail = e.Error.Message;
                }
                else plan = (ImagePlan)e.Result;
                UpdateState();
            };
            scan.RunWorkerAsync();
        }

        void PlaceChanged()
        {
            if (Where == Place.Internal) Scan();
            LoadDisks();
        }

        // What is read of the disks of this PC: which there are, which are offered for that place, and what the Hades of those has
        sealed class DiskReading
        {
            public List<DiskInfo> Disks = new List<DiskInfo>();
            public Keep Keep = new Keep();
            public List<string> Guarded = new List<string>();
            public Exception Failed;
        }

        // (Off the thread of the window: Windows can take seconds to answer, for a drive that is asleep or one that fails. The
        // made-up disks of the tests are not those of this PC: what is kept on them is made up with them.)
        static DiskReading ReadDisks(string image, Place place, long size, TestData test)
        {
            var read = new DiskReading();
            try
            {
                read.Keep = test != null ? test.Keep : Disks.Keeping(image);
                read.Guarded = Disks.Protected();
                foreach (DiskInfo d in test != null ? test.Disks : Disks.List())
                {
                    if (d.Size <= 0) continue; // a card reader with no card in it
                    d.Excluded = Disks.Classify(d, place, size, read.Keep, read.Guarded);
                    d.Kept = Disks.Kept(d, read.Keep); // (an internal disk that is offered may be one that is never erased)
                    PartitionInfo system, storage;
                    if (test != null)
                    {
                        d.DiagnosticsOn = test.Diagnostics.Contains(d);
                        d.HasCertificate = test.Secure.Contains(d);
                    }
                    else if (d.Excluded == null && Pc.Elevated && Disks.FindHades(d, out system, out storage))
                    {
                        d.HasHades = true;
                        d.Hades = system;
                        d.DiagnosticsOn = Disks.DiagnosticsOn(d.Number, system);
                        d.HasCertificate = SbDisk.CertOnDisk(d.Number, system) != null;
                        d.KeyInTpm = d.HasCertificate && SbDisk.KeptByTpm(d.Number, storage);
                        d.Version = Disks.VersionOn(d, system);
                    }
                    read.Disks.Add(d);
                }
            }
            catch (Exception e) { read.Failed = e; }
            return read;
        }

        // The list of disks again: what is there stays on show, with nothing to press, until what is read takes its place
        void LoadDisks()
        {
            ++disksLoaded;
            string image = imagePath;
            Place place = Where;
            long size = plan == null ? 0 : plan.Size;
            TestData test = Test;
            if (test != null && !test.Slowly) { ShowDisks(ReadDisks(image, place, size, test)); return; }
            ++reading;
            int mine = disksLoaded;
            var worker = new BackgroundWorker();
            worker.DoWork += delegate(object s, DoWorkEventArgs e) { e.Result = ReadDisks(image, place, size, test); };
            worker.RunWorkerCompleted += delegate(object s, RunWorkerCompletedEventArgs e)
            {
                --reading;
                if (IsDisposed || mine != disksLoaded) return; // (a later reading takes its place)
                ShowDisks((DiskReading)e.Result);
            };
            worker.RunWorkerAsync();
            UpdateState();
        }

        void ShowDisks(DiskReading read)
        {
            var selected = repair ?? list.SelectedItem as DiskInfo;
            bool repairs = repair != null;
            repair = null;
            keep = read.Keep;
            guarded = read.Guarded;
            loading = true; // (one change of what is chosen, at the end)
            list.BeginUpdate();
            list.Items.Clear();
            excluded = new List<DiskInfo>();
            foreach (DiskInfo d in read.Disks)
                if (d.Excluded == null) list.Items.Add(d);
                else excluded.Add(d);
            for (int i = 0; i < list.Items.Count; ++i)
                if (((DiskInfo)list.Items[i]).SameAs(selected)) list.SelectedIndex = i;
            if (list.SelectedIndex < 0 && list.Items.Count == 1 && Where == Place.Usb) list.SelectedIndex = 0;
            list.EndUpdate();
            loading = false;
            DiskChanged();
            if (repairs && update.Enabled && !Missing && ((DiskInfo)list.SelectedItem).SameAs(selected)) BeginInvoke((Action)StartUpdate);
            if (read.Failed != null)
            {
                Log.Line("disks: " + read.Failed);
                Say(L.F("The disks of this PC could not be read: {0}", read.Failed.Message));
            }
        }

        bool loading;

        void DiskChanged()
        {
            if (loading) return;
            volumeBox.Items.Clear();
            var disk = list.SelectedItem as DiskInfo;
            if (disk != null && disk.HasHades) Scan(); // an update changes the boot menus of the image
            // Whether the Hades of that disk has its diagnostics on: until the user sets the box, it says that,
            // so that an update keeps them (UpdateState, which also knows whether the image can turn them on).
            // (And whether it has its certificate of Secure Boot: the box then starts ticked, and an update keeps it.)
            diskDiagnostics = disk != null && disk.HasHades && disk.DiagnosticsOn;
            diskSecure = disk != null && disk.HasHades && disk.HasCertificate;
            diskKeyInTpm = diskSecure && disk.KeyInTpm;
            if (disk != null && Where == Place.Internal)
            {
                // Any NTFS volume of the disk can give room, also the one that this program, the image or
                // the files of the user are on: Windows shrinks it with what it holds, and nothing is erased.
                foreach (PartitionInfo p in disk.Partitions)
                {
                    if (p.Letter == '\0') continue;
                    VolumeInfo v = null;
                    foreach (VolumeInfo given in disk.Volumes) if (given.Letter == p.Letter) v = given;
                    if (v == null || !v.Ready || v.FileSystem != "NTFS") continue;
                    var choice = new VolumeChoice();
                    choice.Partition = p;
                    choice.Volume = v;
                    volumeBox.Items.Add(choice);
                }
                // the one with most free room first
                int best = -1;
                for (int i = 0; i < volumeBox.Items.Count; ++i)
                {
                    var c = (VolumeChoice)volumeBox.Items[i];
                    if (best < 0 || c.Volume.Size - c.Volume.Used > ((VolumeChoice)volumeBox.Items[best]).Volume.Size - ((VolumeChoice)volumeBox.Items[best]).Volume.Used)
                        best = i;
                }
                if (best >= 0) volumeBox.SelectedIndex = best;
            }
            UpdateState();
        }

        // How much room a partition can give, and why none when it is none (off the thread of the window: Windows looks at what the
        // partition holds, and takes its time)
        static void Measure(DiskInfo disk, VolumeChoice choice, ImagePlan image)
        {
            char letter = choice.Partition.Letter;
            try
            {
                // (a disk that holds what must be kept cannot be used whole: it is not told to be)
                if (disk.PartitionStyle != 2)
                {
                    choice.Problem = disk.Kept == null
                        ? L.T("That disk does not use GPT: it can only be used whole.")
                        : L.T("That disk does not use GPT: no room can be made on it, and it cannot be used whole.");
                    choice.Spare = 0;
                }
                else if (Disks.Encrypted(letter) == 1)
                {
                    choice.Problem = disk.Kept == null
                        ? L.F("{0}: is encrypted with BitLocker: decrypt it first, or use the whole disk.", letter)
                        : L.F("{0}: is encrypted with BitLocker: decrypt it first.", letter);
                    choice.Spare = 0;
                }
                else
                {
                    long least, spare = Operations.Spare(disk.Number, choice.Partition, image, out least);
                    if (spare == 0)
                        choice.Problem = L.F(
                            "{0}: cannot give up enough room (at least {1} must be free, and Windows must be able to move it).", letter,
                            Words.Size(image.System.Size + Operations.StorageLeast));
                    choice.Spare = spare;
                }
            }
            catch (Exception e)
            {
                Log.Line("spare: " + e);
                choice.Problem = L.F("Could not work out how much {0}: can give up ({1})", letter, e.Message);
                choice.Spare = 0;
            }
        }

        void VolumeChanged()
        {
            if (rewording) return;
            var disk = list.SelectedItem as DiskInfo;
            var choice = volumeBox.SelectedItem as VolumeChoice;
            if (disk != null && choice != null && choice.Spare < 0 && plan != null)
            {
                if (Test != null) choice.Spare = Test.Spare;
                else if (measuring != choice)
                {
                    measuring = choice;
                    ImagePlan image = plan;
                    var worker = new BackgroundWorker();
                    worker.DoWork += delegate { Measure(disk, choice, image); };
                    worker.RunWorkerCompleted += delegate
                    {
                        if (measuring == choice) measuring = null;
                        if (!IsDisposed && !busy && volumeBox.SelectedItem == choice) VolumeChanged();
                    };
                    worker.RunWorkerAsync();
                }
            }
            if (choice != null && choice.Spare > 0 && plan != null)
            {
                size.Range(8, (int)Math.Min(99999, (choice.Spare - plan.System.Size) >> 30), 64);
            }
            UpdateState();
        }

        // The serial number is part of what says which disk this is: it is on every row, and in what is asked before it is erased.
        public static string SerialLine(DiskInfo d)
        {
            return d.Serial.Length > 0 ? L.F("Serial number: {0}", d.Serial)
                                       : L.T("Serial number: not reported by this drive");
        }

        void ShowExcluded()
        {
            var sb = new StringBuilder();
            if (Where == Place.Usb)
            {
                sb.AppendLine(L.T("The drives offered here are the ones connected by USB (sticks, external disks, cards) that the image fits on."));
                sb.AppendLine(L.T("If you have just plugged yours in, wait a few seconds and press \"Refresh list\"."));
            }
            else
                sb.AppendLine(L.T("The disks offered here are the internal ones other than the Windows disk. The disk that Windows starts " +
                                  "from is never offered. The disk that this program, the image or your user files are on is offered " +
                                  "only for what erases nothing of it: to make room on it, and to update or remove the Hades that it " +
                                  "has. It can never be used whole, which would erase them."));
            if (excluded.Count > 0)
            {
                sb.AppendLine().AppendLine(L.T("Disks of this PC that are not offered:"));
                foreach (DiskInfo d in excluded)
                    sb.AppendLine().AppendLine("•  " + d.Title).AppendLine("    " + d.Excluded);
            }
            sb.AppendLine().Append(L.F("To keep a disk from ever being offered on this PC, write its serial number in\r\n{0} (one per line).",
                                       @"C:\ProgramData\Hades\discos-protegidos.txt"));
            Note.Show(this, L.T("Disks"), sb.ToString());
        }

        // What the two ways of using an internal disk mean, in full
        void ShowDetails()
        {
            Note.Show(this, beside.Checked ? beside.Text : whole.Text, beside.Checked ? BesideText(plan) : WholeText(plan));
        }

        // The status: why it cannot be done yet, or what came of what was done. While a disk is worked on, what is being done now.
        void Say(string text)
        {
            if (Tell(text)) Flow();
        }

        // (whether the words of the black panel changed: where things go can change with them)
        bool Tell(string text)
        {
            status = text;
            if (busy) { stages.Say(text); return false; }
            var lines = new List<HeroLine>(heroLines);
            // (what is wrong where the list would be is not said twice)
            if (text.Length > 0 && !(list.Items.Count == 0 && text == empty.Text)) lines.Add(new HeroLine("note", text, !go.Enabled && !update.Enabled));
            return hero.Tell(heroTitle, lines, HeroFoot);
        }

        // The image as people know it: "LibreELEC Hades 3.0", from the name of the file of a release; any other file by its name
        static string ImageTitle(string path)
        {
            string version = ImageVersion(path);
            return version != null ? "LibreELEC Hades " + version : Path.GetFileName(path);
        }

        // ... and the version alone; null where the name does not say it
        static string ImageVersion(string path)
        {
            var m = System.Text.RegularExpressions.Regex.Match(Path.GetFileName(path ?? ""), @"^LibreELEC-Hades-(\d+(?:\.\d+)*(?:-rc\d+)?)-Generic\.x86_64\.img(?:\.gz)?$");
            return m.Success ? m.Groups[1].Value : null;
        }

        void UpdateState()
        {
            Color color = Ui.Faint;
            bool usable = false;
            // (what the signed list says comes first: an image whose signature does not hold is never written, whatever its
            // .sha256 says; one that is not signed is written only after its question, AskUnsigned)
            bool signedOk = origin != null && origin.Result == Origin.Verified;
            bool noMatch = origin != null && origin.Result == Origin.NoMatch && (imageState == "ok" || imageState == "unchecked");
            imageName.Text = imagePath == null ? L.T("There is no image yet") : ImageTitle(imagePath);
            imageButton.Text = imagePath == null ? L.T("Choose...") : L.T("Choose another...");
            tips.SetToolTip(imageName, imagePath ?? "");
            if (noMatch)
            {
                imageLabel.Text = origin.What == Found.Withdrawn
                    ? L.T("A release that LibreELEC Hades has withdrawn: it is not written")
                    : L.T("Not the image that LibreELEC Hades signed: it is not written");
                color = Ui.Danger;
            }
            else switch (imageState)
            {
                case "ok":
                    imageLabel.Text = signedOk ? L.T("Signed by Hades and complete") : L.T("Complete, but not signed by Hades");
                    if (!signedOk) color = Ui.WarmText;
                    usable = true;
                    break;
                case "checking":
                    imageLabel.Text = L.T("Checking the image...");
                    break;
                case "unchecked":
                    imageLabel.Text = L.T("Not signed, and without its .sha256 file: it cannot be checked");
                    color = Ui.WarmText;
                    usable = true;
                    break;
                default:
                    imageLabel.Text = ImageTrouble();
                    if (imageState != "none") color = Ui.Danger;
                    break;
            }
            imageLabel.ForeColor = color;

            var disk = list.SelectedItem as DiskInfo;
            var choice = volumeBox.SelectedItem as VolumeChoice;
            bool internalPlace = Where == Place.Internal;
            bool besideMode = internalPlace && beside.Checked;
            bool has = disk != null && disk.HasHades;
            beside.Visible = whole.Visible = details.Visible = internalPlace;
            // (not for a disk that has Hades already: nothing is put next to it, so there is no partition to shrink)
            // (how much a partition can give is known with the image)
            volume.Visible = size.Visible = besideMode && disk != null && !has && !Missing;
            // (on a USB drive: when the chosen one has Hades, to make it a normal drive again)
            remove.Visible = internalPlace || has;
            missing.Text = internalPlace ? L.T("Don't see your disk?")
                                         : L.T("Don't see your drive?");

            // the box of Secure Boot: offered when the image can do it; it starts as the Hades of the chosen disk is (ticked when it has its
            // certificate), and then as the user sets it
            // (an image that is still to be downloaded can: what is set here waits for it)
            bool canSecure = Missing || plan != null && plan.SecureState == 1;
            bool wantSecure = canSecure && (secureAsked ?? diskSecure);

            // what the first start finds answered: the image is read through for it, to know where it takes it. The page of it asks for that
            // too, so that it can say whether the image takes it
            bool wantAnswers = Answers.Any, takesAnswers = plan == null || !plan.Scanned || plan.Answers != null;

            // (a disk that cannot be used whole is told before anything is downloaded for it)
            string keeps = disk == null || !internalPlace || besideMode || disk.Kept == null ? null
                : disk.Kept.Length > 0
                ? L.F("That disk cannot be used whole: it holds this program, the image or your files ({0}). Make room on it instead.", disk.Kept)
                : L.T("That disk cannot be used whole: it holds this program, the image or your files. Make room on it instead.");
            string problem = null;
            if (busy) problem = null;
            else if (noMatch) problem = OriginText(origin);
            else if (!usable) problem = Missing && !has && keeps != null ? keeps : "";
            else if (list.Items.Count == 0)
                problem = reading > 0 ? L.T("Looking at the drives of this PC...") : Disks.NothingToOffer(excluded, Where);
            else if (disk == null)
                problem = internalPlace ? L.T("Choose a disk from the list.")
                                        : L.T("Choose a drive from the list.");
            else if (internalPlace && scanning)
                problem = L.T("Reading the image to prepare it for an internal disk...");
            else if (internalPlace && (plan == null || !plan.Scanned)) problem = "";
            else if (wantSecure && (scanning || plan == null || !plan.Scanned))
                problem = L.T("Reading the image to prepare Secure Boot...");
            else if (wantAnswers && (scanning || plan == null || !plan.Scanned))
                problem = L.T("Reading the image to leave it ready...");
            else if (Answers.Any && !Answers.Fits)
                problem = L.T("Something in “Leave it ready” is not complete: look at it in More options.");
            else if (keeps != null) problem = keeps;
            else if (besideMode && has) problem = Operations.AlreadyThere;
            // (a disk that holds what must be kept is not told to be used whole, which it cannot be)
            else if (besideMode && !plan.StorageAnywhere)
                problem = disk.Kept == null
                    ? L.T("This Hades image is older than this option: with it, only the whole disk can be used.")
                    : L.T("This Hades image is older than this option, and that disk cannot be used whole: use another disk.");
            else if (besideMode && choice == null)
                problem = disk.Kept == null
                    ? L.T("That disk has no NTFS partition with a drive letter to take space from: it can only be used whole.")
                    : L.T("That disk has no NTFS partition with a drive letter to take space from, and it cannot be used whole.");
            else if (besideMode && choice.Spare < 0)
                problem = L.F("Working out how much room {0}: can give...", choice.Partition.Letter);
            else if (besideMode && choice.Spare == 0) problem = choice.Problem ?? "";
            string said = status;
            if (!busy) said = problem ?? "";
            if (besideMode && choice != null && choice.Spare > 0 && problem == null && !busy)
                said = L.F("{0}: can give up to {1}. Hades will use {2} GB for your data and 1 GB for the system.",
                           choice.Partition.Letter, Words.Size(choice.Spare), size.Value);

            // a disk that already has Hades: updating it comes first, and installing anew is the other button
            updates = has;
            update.Visible = has;
            update.Text = Missing ? L.T("Download and update") : L.T("Update");
            update.Enabled = !busy && reading == 0 && has && (Missing || usable && plan != null && plan.Scanned);
            go.Outline = has;
            go.Text = has ? L.T("Install from scratch...") : Missing ? L.T("Download and install") : besideMode ? L.T("Make room and install") : L.T("Install");
            go.Enabled = !busy && reading == 0 && (problem == null || Missing && !has && keeps == null);
            // (with an image that cannot be used, what is wrong with it is said next to the image)
            if (has && usable && !busy && (problem == null || problem.Length == 0 || besideMode))
                said = scanning || plan == null || !plan.Scanned ? L.T("Reading the image...") : "";
            imageButton.Enabled = download.Enabled = list.Enabled = usb.Enabled = !busy;
            refresh.Enabled = !busy && reading == 0;
            railInstall.Enabled = railTools.Enabled = railRestart.Enabled = railLanguage.Enabled = !busy;
            missing.Enabled = details.Enabled = remove.Enabled = moreOptions.Enabled = !busy;

            // The box of the diagnostics. An image from before them has no switch to turn on: the box is off
            // and says why. One that has them on already writes them on whatever is asked: the box is on,
            // cannot be changed, and says so. Else it is what the user set it to, and until then what the
            // chosen disk has.
            bool switchable = plan != null && plan.SwitchOffset >= 0;
            bool always = plan != null && plan.SwitchOn;
            if (!busy) diagnostics.Checked = always || (switchable && (diagnosticsAsked ?? diskDiagnostics));
            diagnostics.Enabled = !busy && switchable;
            diagnostics.Detail = always
                ? L.T("This image always saves them.")
                : switchable || plan == null
                ? L.T("Hades writes on its drive what happens as it runs, to find out why something does not work.")
                : L.T("This image cannot: a more recent one is needed.");
            if (!busy) secureBox.Checked = wantSecure;
            secureBox.Enabled = !busy && canSecure;
            secureBox.Detail = imageState == "checking" && plan == null || plan != null && plan.SecureState == 0
                ? L.T("Checking the image...")
                : canSecure || plan == null ? L.T("Only if this PC keeps Secure Boot turned on.")
                : L.T("This image cannot: a more recent one is needed.");
            string[] left = Answers.Said();
            ready.Detail = left.Length == 0 ? L.T("The language, the time zone, the name, the Wi-Fi and the shared folders: Hades does not ask for them on the TV")
                         : takesAnswers ? L.F("Left ready: {0}", L.List(left)) : Setup.TooOld;
            // the space for films: only on a USB drive, and only in an installation from scratch
            long filmsHades = FilmsOn(), filmsSize = filmsHades > 0 ? new Films(disk.Size, filmsHades).Size : 0;
            string noFilms = !FilmsWanted || disk == null || filmsHades > 0 ? null
                           : internalPlace ? L.T("A disk inside the PC has no space for films: it is only made on a USB drive.")
                                           : L.F("There is no room for a space for films on this drive: it takes one of {0} or more.", Words.Size(Films.HadesLeast + Films.Least + (1L << 30)));
            films.Detail = !FilmsWanted ? L.T("Part of the USB drive for your films, which Windows and Hades both see")
                         : noFilms ?? (disk == null ? L.T("It will be made on the USB drive that you choose") : L.F("{0} GB for Hades, {1} for films", filmsHades >> 30, Words.Size(filmsSize)));
            var on = new List<string>();
            if (left.Length > 0 && takesAnswers) on.Add(ready.Text);
            if (FilmsWanted && noFilms == null) on.Add(films.Text);
            if (secureBox.Checked) on.Add(secureBox.Text);
            if (diagnostics.Checked) on.Add(diagnostics.Text);
            moreOptions.Detail = on.Count > 0 ? L.List(on.ToArray()) : L.T("First start, space for films, Secure Boot and diagnostics");
            inside.Enabled = !busy && Uefi;
            beside.Enabled = whole.Enabled = volume.Enabled = size.Enabled = !busy;
            empty.Text = list.Items.Count > 0 ? "" : reading > 0 ? L.T("Looking at the drives of this PC...") : usable || Missing ? Disks.NothingToOffer(excluded, Where) : "";

            // what is going to happen, on the black panel
            // (what cannot be done yet is all that it says then)
            bool able = usable && !noMatch && disk != null, blocked = problem != null && !has;
            heroLines = new List<HeroLine>();
            if (!able)
            {
                heroTitle = "LibreELEC Hades";
                if (Missing) heroLines.Add(new HeroLine("shield", L.T("Hades is downloaded and its signature is checked. Nothing is erased without asking you first")));
            }
            else if (has)
            {
                heroTitle = L.T("Update this Hades");
                if (disk.Version != null) heroLines.Add(new HeroLine("disk", L.F("This drive has {0} now", disk.Version)));
                heroLines.Add(new HeroLine("ok", L.T("Your settings and your add-ons stay as they are")));
                if (Disks.Older(ImageVersion(imagePath), disk.Version))
                    heroLines.Add(new HeroLine("past", L.F("The image is of {0}, an earlier version: settings that only {1} knows may be lost", ImageVersion(imagePath), disk.Version), true));
                heroLines.Add(new HeroLine("shield", L.T("Windows and the other disks of this PC are not touched")));
            }
            else if (besideMode)
            {
                heroTitle = L.T("Hades next to your files");
                heroLines.Add(new HeroLine("ok", choice != null ? L.F("What you keep on {0}: stays there", choice.Partition.Letter)
                                                                : L.T("What you keep on this disk stays there")));
                heroLines.Add(new HeroLine("shield", L.T("Windows still starts first")));
            }
            else
            {
                heroTitle = L.F("Hades on your {0}", disk.ShownName);
                heroLines.Add(new HeroLine(internalPlace ? "disk" : "usb", internalPlace ? L.T("What is on this disk now is erased")
                                                                                         : L.T("What is on this drive now is erased")));
                heroLines.Add(new HeroLine("shield", L.T("Windows and the other disks of this PC are not touched")));
            }
            if (blocked && !Missing) heroLines.Clear();
            if (able && !blocked && !has && wantAnswers)
                heroLines.Add(takesAnswers ? new HeroLine("ready", L.F("Left ready: {0}", L.List(left)))
                                           : new HeroLine("note", Setup.TooOld, true));
            if (able && !blocked && !has && !besideMode && FilmsWanted)
                heroLines.Add(noFilms != null ? new HeroLine("note", noFilms, true)
                                              : new HeroLine("film", L.F("{0} GB for Hades, {1} for films", filmsHades >> 30, Words.Size(filmsSize))));
            if ((able && !blocked || Missing && !has) && SecureNow == 1)
                heroLines.Add(wantSecure
                    ? new HeroLine("ok", L.T("Hades will start with Secure Boot: the first time, a blue screen asks you to accept its key, and this " +
                                             "program tells you how"))
                    : new HeroLine("note", canSecure && has
                          ? L.T("Secure Boot is turned on in this PC: turn on “Start with Secure Boot” in More options, and Hades starts with it")
                          : canSecure && secureAsked == null
                          ? L.T("Secure Boot is turned on in this PC: Hades can start with it, and you choose that before anything is written")
                          : SecureOff, true));
            Tell(busy ? status : said);
            ShowPage();
            if (tool != null) ArrangeTool();
            else Flow();
            // Secure Boot and what is left ready need the image read through, once (where the boot loader, the kernel and the answers are)
            if ((wantSecure || wantAnswers || page == Page.Setup) && usable && !busy && plan != null && !plan.Scanned && !scanning) Scan();
            GoOn(imageState == "checking" || scanning || reading > 0 ||
                 usable && plan != null && !plan.Scanned && (internalPlace || has || wantSecure || wantAnswers) ||
                 plan != null && plan.SecureState == 0 && (SecureNow == 1 || secureAsked == true));
        }

        // Why the image cannot be used, when it cannot.
        string ImageTrouble()
        {
            switch (imageState)
            {
                case "none":
                    return L.T("There is no Hades image (.img.gz) next to this program. Choose one, or download it.");
                case "damaged":
                    return L.T("The image is damaged or incomplete (its checksum does not match). Copy it again.");
                case "unreadable":
                    return L.F("The image cannot be read: {0}", imageDetail);
                case "unusable":
                    return L.F("This image cannot be used: {0}", imageDetail);
                default:
                    return "";
            }
        }

        // For the screenshots of the tests: disks that are not those of this PC.
#pragma warning disable 649 // (set only by the tests, which the published program does not carry: there Test stays null)
        public sealed class TestData
        {
            public List<DiskInfo> Disks = new List<DiskInfo>();
            public Keep Keep = new Keep(); // what must not be erased, on those disks
            public long Spare;
            public List<DiskInfo> Diagnostics = new List<DiskInfo>(); // those whose Hades has its diagnostics on
            public bool Bios;          // that PC starts by BIOS
            public bool Slowly;        // read them off the thread of the window, as those of this PC
            public List<DiskInfo> Secure = new List<DiskInfo>();      // those whose Hades has its certificate of Secure Boot
            public Enroll.Look Look = new Enroll.Look();               // what the PC says (BitLocker, the CA of Microsoft)
            public PcReading This = new PcReading();                   // ... of its graphics card and of its displays
            public DriveCheck Check;   // what the check of a drive found
            public DiagCopy Diag;      // what its diagnostics saved
            public SettingsCopy Copy;  // its settings, to copy
            public Mover.Offer Move;   // where it can move to
            public KeyDrive Key;       // what the page of the code reads of it
            public string KeyLetters;  // the code that it makes, always the same one
            public Func<bool, DownloadForm> Download; // the window of the download, of a channel of the tests (null: that of the releases)
            public Action<string, bool> KeyWork; // in the place of what writes it, or takes it off (KeyJob.Do); null: nothing
            public GoBack Back;        // what the page of going back reads of it
            public Action<bool, bool> BackWork;  // ... in the place of GoBack.Do
        }
        public static TestData Test;
#pragma warning restore 649
    }
}
