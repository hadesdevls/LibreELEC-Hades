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
    // "Type ERASE to go on."
    sealed class ConfirmForm : Form
    {
        readonly TextBox box = new TextBox();
        readonly PillButton ok = new PillButton(), cancel = new PillButton();
        readonly Label what = new Label();
        readonly Panel top = new Panel();
        readonly string banner, word;
        readonly bool danger;

        // word: what has to be typed before the button of the action can be pressed. null: nothing is typed
        // (a second question about something that was confirmed that way already), and it is Cancel that
        // the Enter key presses.
        public ConfirmForm(string banner, bool danger, string details, string word, string action)
        {
            bool typed = word != null;
            this.banner = banner;
            this.word = word;
            this.danger = danger;
            Text = L.T("Confirm");
            Font = Ui.F(13f);
            BackColor = Ui.Back;
            ForeColor = Ui.Text;
            FormBorderStyle = FormBorderStyle.FixedDialog;
            MaximizeBox = MinimizeBox = false;
            ShowIcon = false;
            StartPosition = FormStartPosition.CenterParent;
            AutoScaleMode = AutoScaleMode.None;
            int width = 560, inner = width - 48;
            // as tall as what it has to say
            int say = TextRenderer.MeasureText(details, Font, new Size(Ui.S(inner), 0), TextFormatFlags.WordBreak).Height;
            say = Math.Max(Ui.S(60), say + Ui.S(6));
            // the banner: its words on one line, or on two where a translation does not fit on one (PaintBanner), and taller where
            // even those do not fit in it
            int head = Ui.S(56), words = Ui.S(width) - Ui.S(80);
            if (Ui.OneLine(null, banner, Ui.F(17f, "semi"), BannerFlags) > words)
                head = Math.Max(head, Ui.LinesHeight(null, banner, Ui.F(17f, "semi"), words, BannerFlags) + Ui.S(12));
            int y = Ui.S(56 + 18) + head - Ui.S(56);
            ClientSize = new Size(Ui.S(width), y + say + (typed ? Ui.S(14 + 24 + 4 + 30) : 0) + Ui.S(18 + 40 + 22));

            top.SetBounds(0, 0, Ui.S(width), head);
            top.BackColor = danger ? Color.FromArgb(150, 28, 30) : Ui.Ink;
            top.Paint += PaintBanner;

            what.Text = details;
            what.ForeColor = Ui.Text;
            what.SetBounds(Ui.S(24), y, Ui.S(inner), say);
            y += say;

            var ask = new Label();
            ask.Text = L.F("To continue, type {0}:", word);
            ask.Font = Ui.F(13f, "semi");
            ask.SetBounds(Ui.S(24), y + Ui.S(14), Ui.S(inner), Ui.S(24));
            box.Font = Ui.F(15f);
            box.BackColor = Ui.Field;
            box.ForeColor = Ui.Text;
            box.SetBounds(Ui.S(24), y + Ui.S(14 + 28), Ui.S(220), Ui.S(30));
            box.CharacterCasing = CharacterCasing.Upper;
            box.TextChanged += delegate { ok.Enabled = L.Typed(box.Text, word); };
            ask.Visible = box.Visible = typed;
            if (typed) y += Ui.S(14 + 24 + 4 + 30);

            y += Ui.S(18);
            ok.Text = action;
            ok.Enabled = !typed;
            ok.DialogResult = DialogResult.OK;
            ok.Font = Ui.F(14f, "semi");
            ok.BackColor = danger ? Ui.Danger : Ui.Primary;
            ok.ForeColor = danger ? Color.White : Ui.PrimaryText;
            ok.SetBounds(Ui.S(width - 24 - 108 - 10 - 210), y, Ui.S(210), Ui.S(40));
            cancel.Text = L.T("Cancel");
            cancel.DialogResult = DialogResult.Cancel;
            cancel.Font = Ui.F(14f);
            cancel.Outline = true;
            cancel.ForeColor = Ui.Text;
            cancel.SetBounds(Ui.S(width - 24 - 108), y, Ui.S(108), Ui.S(40));
            // each button as wide as its text, towards the left, up to the margin (past it the text of the action goes on two lines)
            int gap = cancel.Left - ok.Right;
            int grow = Math.Max(0, Ui.ButtonWidth(cancel) - cancel.Width);
            if (grow > 0) cancel.SetBounds(cancel.Left - grow, y, cancel.Width + grow, cancel.Height);
            int right = cancel.Left - gap, left = Math.Max(Ui.S(24), right - Math.Max(ok.Width, Ui.ButtonWidth(ok)));
            if (left != ok.Left || right != ok.Right) ok.SetBounds(left, y, right - left, ok.Height);
            AcceptButton = typed ? ok : cancel;
            CancelButton = cancel;
            Controls.AddRange(new Control[] { what, ask, box, ok, cancel, top });
            if (!typed) ActiveControl = cancel;
        }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            Ui.DarkTitleBar(Handle);
        }

        void PaintBanner(object sender, PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
            if (!danger) Ui.DrawMark(g, Ui.Sf(36), top.Height / 2f, Ui.Sf(11), Ui.Disc, true, false);
            else
            {
                // a triangle with a bar and a point: this one erases
                float cx = Ui.Sf(36), cy = top.Height / 2f, s = Ui.Sf(13);
                using (var pen = new Pen(Color.White, Math.Max(1.5f, Ui.Sf(2f))) { LineJoin = System.Drawing.Drawing2D.LineJoin.Round })
                {
                    g.DrawPolygon(pen, new[] { new PointF(cx, cy - s), new PointF(cx + s * 1.15f, cy + s * 0.85f), new PointF(cx - s * 1.15f, cy + s * 0.85f) });
                    g.DrawLine(pen, cx, cy - s * 0.3f, cx, cy + s * 0.3f);
                }
                using (var b = new SolidBrush(Color.White)) g.FillEllipse(b, cx - Ui.Sf(1.3f), cy + s * 0.5f, Ui.Sf(2.6f), Ui.Sf(2.6f));
            }
            Ui.DrawFolded(g, banner, Ui.F(17f, "semi"), new Rectangle(Ui.S(64), 0, top.Width - Ui.S(80), top.Height), Color.White, BannerFlags);
        }

        const TextFormatFlags BannerFlags = TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis |
                                            TextFormatFlags.NoPadding;

        // (for the tests) whether the button of the action can be pressed without typing anything, whether
        // the Enter key presses it, and what the question says
        // (the Enter key presses the button that has the focus, and where none has it, the default one)
        public bool ActionReady { get { return ok.Enabled; } }
        public bool EnterActs { get { return AcceptButton == ok && ActiveControl != cancel; } }
        public bool EnterCancels { get { return AcceptButton == cancel && ActiveControl == cancel; } }
        public string Said { get { return what.Text; } }
#if HADES_TESTS
        // ... and the answer of a person who wants it: the word is typed and the button pressed. What was typed.
        public string AnswerYes()
        {
            if (word != null) box.Text = word;
            ok.PerformClick();
            return word ?? "(nothing)";
        }
#endif
    }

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

    sealed class MainForm : Form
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

        readonly Panel header = new Panel();     // the band at the top; in direction B the bar at the left
        readonly LinkLabel language = new LinkLabel();
        readonly LinkLabel restart = new LinkLabel(); // "Restart into LibreELEC Hades..." (FirmwareBoot), above the language
        // The same, as a button where it is seen: next to a drive that has Hades (in the notice of a USB drive, under the options of a
        // disk inside the PC) and in the last panel; each with the box for a shortcut on the desktop, off until the user ticks it
        readonly Panel restartRow = new Panel();
        readonly PillButton restartButton = new PillButton();
        readonly CheckBox restartShortcut = new ThemedCheck();
        readonly PillButton doneRestart = new PillButton();
        readonly CheckBox doneShortcut = new ThemedCheck();
        bool shortcutWanted;     // what the user set those boxes to (the two say the same, and the question starts so)
        readonly StepHead one = new StepHead(), two = new StepHead();
        readonly Panel line1 = new Panel();
        readonly Label imageLabel = new Label();
        readonly PillButton imageButton = new PillButton();
        readonly LinkLabel download = new LinkLabel();   // "Download...": DownloadForm, the only use of the network
        readonly RadioButton usb = new ThemedRadio();
        readonly RadioButton inside = new ThemedRadio();
        readonly Panel listFrame = new Panel();
        readonly ListBox list = new ListBox();
        readonly LinkLabel missing = new LinkLabel();
        readonly PillButton refresh = new PillButton();
        readonly Panel options = new Panel();
        readonly Callout notice = new Callout();
        readonly RadioButton beside = new ThemedRadio();
        readonly RadioButton whole = new ThemedRadio();
        readonly Callout explain = new Callout();
        readonly Label volumeLabel = new Label();
        readonly ComboBox volumeBox = new ComboBox();
        readonly Label sizeLabel = new Label();
        readonly NumericUpDown sizeBox = new NumericUpDown();
        readonly Label sizeUnit = new Label();
        readonly LinkLabel remove = new LinkLabel();
        readonly CheckBox diagnostics = new ThemedCheck();
        readonly CheckBox secureBox = new ThemedCheck();
        readonly SlimBar bar = new SlimBar();
        readonly Label status = new Label();
        readonly PillButton go = new PillButton();
        readonly PillButton update = new PillButton();
        readonly Panel donePanel = new Panel();
        readonly PillButton close = new PillButton();
        readonly WorkList stages = new WorkList();
        bool showSteps;          // the stages are on show instead of the options while a disk is worked on
        // The panel of "done" is on show. Then what is behind it is not made again, neither for a device that comes or goes
        // nor for a display of another scale: UpdateState would put back what the panel hides, and the keyboard would reach
        // it behind the panel. What was skipped is done when the panel goes (HideDone).
        bool done, doneSkippedDevices, doneSkippedState;
        readonly List<Control> doneHid = new List<Control>();   // what ShowDone hid, to put back
        int disksLoaded;         // (for the tests) how many times the list of disks was made
        readonly Timer deviceTimer = new Timer();
        readonly Stopwatch clock = new Stopwatch();
        readonly int[] stepState = new int[3];  // of the three steps: 0 not yet, 1 now, 2 done
        readonly string[] stepSub = new string[] { "", "", "" };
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
        bool diskDiagnostics;    // the Hades of the chosen disk has its diagnostics on (read when the disk is chosen)
        bool? diagnosticsAsked;  // what the user set the box of the diagnostics to; null: not touched, it follows the disk
        bool diskSecure;         // the Hades of the chosen disk has its certificate of Secure Boot (HADES-SB.CER on its system partition)
        bool? secureAsked;       // what the user set the box of Secure Boot to; null: not touched, it follows the disk
        SbJob doneSecure;        // what the last panel says of Secure Boot (null: it was not asked for)
        DiskInfo doneDisk;       // what the last panel says (ShowDone), to say it in the other language
        Place donePlace;
        bool doneUpdated;
        DiagKeep doneDiag;       // what became of the folder hades-diag in that update (null: not an update)

        Place Where { get { return inside.Checked ? Place.Internal : Place.Usb; } }

        public MainForm(string image)
        {
            if (!Ui.FixedScale) Ui.Scale = Ui.SystemScale();
            Ui.Apply();
            AutoScaleMode = AutoScaleMode.None;
            FormBorderStyle = FormBorderStyle.FixedSingle;
            MaximizeBox = false;
            StartPosition = FormStartPosition.CenterScreen;
            BackColor = Ui.Back;
            ForeColor = Ui.Text;
            Icon = Ui.AppIcon(true);

            header.Paint += PaintHeader;
            language.LinkClicked += delegate { ShowLanguages(); };
            language.BackColor = Color.Transparent;
            header.Controls.Add(language);
            restart.LinkClicked += delegate { AskRestart(); };
            restart.BackColor = Color.Transparent;
            header.Controls.Add(restart);
            restartButton.Outline = true;
            restartButton.Click += delegate { AskRestart(); };
            // (a click or the space bar, not a change that this program makes)
            restartShortcut.Click += delegate { shortcutWanted = restartShortcut.Checked; };
            restartRow.Controls.AddRange(new Control[] { restartButton, restartShortcut });
            restartRow.Visible = false;
            doneRestart.Outline = true;
            doneRestart.Click += delegate { AskRestart(); };
            doneShortcut.Click += delegate { shortcutWanted = doneShortcut.Checked; };

            one.Number = 1;
            two.Number = 2;
            imageButton.Click += delegate { ChooseImage(); };
            download.LinkClicked += delegate { ChooseDownload(); };
            imageButton.Outline = true;
            refresh.Outline = true;

            usb.Checked = true;
            usb.CheckedChanged += delegate { if (usb.Checked) PlaceChanged(); };
            inside.CheckedChanged += delegate { if (inside.Checked) PlaceChanged(); };

            listFrame.Controls.Add(list);
            list.Dock = DockStyle.Fill;
            list.DrawMode = DrawMode.OwnerDrawFixed;
            list.IntegralHeight = false;
            list.BorderStyle = BorderStyle.None;
            list.DrawItem += DrawDisk;
            list.SelectedIndexChanged += delegate { DiskChanged(); };
            missing.LinkClicked += delegate { ShowExcluded(); };
            refresh.Click += delegate { LoadDisks(); };

            beside.Checked = true;
            beside.CheckedChanged += delegate { if (beside.Checked) UpdateState(); };
            whole.CheckedChanged += delegate { if (whole.Checked) UpdateState(); };
            volumeBox.DropDownStyle = ComboBoxStyle.DropDownList;
            volumeBox.HandleCreated += delegate { Ui.DarkControl(volumeBox); };
            sizeBox.HandleCreated += delegate { Ui.DarkControl(sizeBox); };
            volumeBox.SelectedIndexChanged += delegate { VolumeChanged(); };
            sizeBox.Minimum = 9;
            sizeBox.Maximum = 9;
            sizeBox.ValueChanged += delegate { UpdateState(); };
            sizeUnit.Text = "GB";
            remove.LinkClicked += delegate { StartRemove(); };
            // (the row of the restart goes inside the notice of a USB drive, and here for a disk inside the PC: PlaceRestartRow)
            options.Controls.AddRange(new Control[] { restartRow, notice, beside, whole, explain, volumeLabel, volumeBox, sizeLabel, sizeBox,
                                                      sizeUnit, remove });

            // (for every way of installing and for an update: under what each of them asks)
            // (a click or the space bar, not a change that this program makes)
            diagnostics.Click += delegate { diagnosticsAsked = diagnostics.Checked; };
            secureBox.Click += delegate { SecureClicked(); };

            bar.Maximum = 1000;
            // (a status that takes more lines moves the buttons down: Flow)
            status.TextChanged += delegate { Flow(); };
            go.Click += delegate { Start(); };
            update.Visible = false;
            update.Click += delegate { StartUpdate(); };

            donePanel.Visible = false;
            close.Click += delegate { Close(); };
            donePanel.Controls.Add(close);
            donePanel.Controls.Add(doneRestart);
            donePanel.Controls.Add(doneShortcut);

            Controls.AddRange(new Control[] { donePanel, header, one, line1, imageLabel, imageButton, download, two, usb, inside, listFrame, missing,
                                              refresh, options, stages, secureBox, diagnostics, bar, status, go, update });
            // the header is the last stop of the Tab key: the keyboard starts where it did, not at the language link
            header.TabIndex = Controls.Count;

            deviceTimer.Interval = 1200;
            deviceTimer.Tick += delegate { deviceTimer.Stop(); DevicesChanged(); };

            if (!Native.Uefi) inside.Enabled = false;
            LayoutAll();
            SetTexts();
            SetImage(image);
            LoadDisks();
        }

        // Where things go. Every number is in pixels of a display at 100 % and goes through Ui.S: this is run
        // again when the window is moved to a display of another scale.
        int X0 { get { return 216; } }   // the bar at the side
        int Top0 { get { return 36; } }   // the top of the first step
        const int WindowHeight = 718;
        // How tall the window is: WindowHeight, or more where a translation needs it (Flow, BuildDone). It stays so for the language
        // and the scale (LayoutAll and SetTexts start it again), so that the window does not jump as the choices change.
        int windowHigh = WindowHeight;

        // a control of the content, x and y from the left of the content
        void B(Control c, int x, int y, int w, int h) { c.SetBounds(Ui.S(X0 + x), Ui.S(y), Ui.S(w), Ui.S(h)); }
        // a control inside another one
        static void R(Control c, int x, int y, int w, int h) { c.SetBounds(Ui.S(x), Ui.S(y), Ui.S(w), Ui.S(h)); }

        void LayoutAll()
        {
            int T = Top0;
            windowHigh = WindowHeight;
            SuspendLayout();
            Font = Ui.F(13f);
            ClientSize = new Size(Ui.S(X0 + 760), Ui.S(windowHigh));
            header.BackColor = Ui.Ink;
            header.SetBounds(0, 0, Ui.S(216), Ui.S(windowHigh));
            language.Font = Ui.F(13f);
            language.LinkColor = language.VisitedLinkColor = Ui.InkSoft;
            language.ActiveLinkColor = Color.White;
            language.DisabledLinkColor = Color.FromArgb(128, 134, 150);
            R(language, 24, windowHigh - 44, 168, 22);
            language.TextAlign = ContentAlignment.MiddleLeft;
            restart.Font = Ui.F(12.5f);
            restart.LinkColor = restart.VisitedLinkColor = Ui.InkSoft;
            restart.ActiveLinkColor = Color.White;
            R(restart, 24, windowHigh - 92, 180, 42);

            one.Numbered = two.Numbered = false; // the steps are numbered in the bar at the side
            B(one, 24, T, 560, 28);
            one.Font = two.Font = Ui.F(15f, "semi");
            imageLabel.Font = Ui.F(13f);
            B(imageLabel, 24, T + 30, 564, 38);
            B(imageButton, 596, T - 2, 140, 32);
            imageButton.Font = Ui.F(13f);
            B(download, 596, T + 36, 140, 22);
            download.TextAlign = ContentAlignment.MiddleCenter;
            download.LinkColor = download.VisitedLinkColor = Ui.Dark ? Ui.WarmText : Color.FromArgb(40, 80, 170);
            download.ActiveLinkColor = Ui.Text;
            line1.BackColor = Ui.Hair;
            B(line1, 24, T + 72, 712, 1);
            B(two, 24, T + 82, 560, 28);
            B(usb, 26, T + 114, 300, 24);
            B(inside, 336, T + 114, 400, 24);
            usb.ForeColor = inside.ForeColor = Ui.Text;
            B(listFrame, 24, T + 142, 712, 134);
            listFrame.BackColor = Ui.Hair;
            listFrame.Padding = new Padding(1);
            list.BackColor = Ui.Back;
            list.ItemHeight = Ui.S(66);
            B(missing, 24, T + 286, 300, 22);
            missing.LinkColor = missing.VisitedLinkColor = Ui.Dark ? Ui.WarmText : Color.FromArgb(40, 80, 170);
            missing.ActiveLinkColor = Ui.Text;
            missing.DisabledLinkColor = Ui.TextOff;
            B(refresh, 606, T + 282, 130, 30);
            refresh.Font = Ui.F(13f);

            B(options, 24, T + 318, 712, 194);
            B(stages, 24, T + 320, 712, 150);
            stages.Visible = false;
            R(notice, 0, 0, 712, 60);
            notice.Padding = new Padding(Ui.S(16), Ui.S(8), Ui.S(10), Ui.S(8));
            notice.BackColor = Ui.CalloutBack;
            notice.ForeColor = Ui.Dark ? Ui.Text : Color.FromArgb(70, 50, 10);
            notice.Bar = Ui.CalloutBar;
            // (where the row of the restart goes, and the size of the notice, are set by UpdateState: they depend on what is chosen)
            restartButton.Font = doneRestart.Font = Ui.F(13f);
            restartButton.ForeColor = doneRestart.ForeColor = Ui.Text;
            restartShortcut.Font = doneShortcut.Font = Ui.F(13f);
            restartShortcut.ForeColor = doneShortcut.ForeColor = Ui.Text;
            R(beside, 2, 0, 330, 24);
            R(whole, 338, 0, 330, 24);
            beside.ForeColor = whole.ForeColor = Ui.Text;
            R(explain, 0, 28, 712, 102);
            explain.BackColor = Ui.Surface;
            explain.ForeColor = Ui.Text;
            explain.Bar = Ui.Hair;
            explain.Padding = new Padding(Ui.S(16), Ui.S(6), Ui.S(8), Ui.S(5));
            R(volumeLabel, 0, 142, 176, 22);
            R(volumeBox, 178, 138, 250, 26);
            R(sizeLabel, 446, 142, 132, 22);
            R(sizeBox, 580, 139, 72, 26);
            R(sizeUnit, 656, 142, 50, 22);
            R(remove, 0, 172, 400, 22);
            volumeLabel.ForeColor = sizeLabel.ForeColor = sizeUnit.ForeColor = Ui.Text;
            volumeBox.BackColor = sizeBox.BackColor = Ui.Field;
            volumeBox.ForeColor = sizeBox.ForeColor = Ui.Text;
            volumeBox.FlatStyle = FlatStyle.Standard;
            remove.LinkColor = remove.VisitedLinkColor = Ui.Dark ? Ui.WarmText : Color.FromArgb(40, 80, 170);
            remove.ActiveLinkColor = Ui.Text;
            remove.DisabledLinkColor = Ui.TextOff;

            B(secureBox, 26, T + 512, 710, 22);
            secureBox.ForeColor = Ui.Text;
            B(diagnostics, 26, T + 534, 710, 22);
            diagnostics.ForeColor = Ui.Text;
            B(bar, 24, T + 560, 712, 16);
            B(status, 24, T + 578, 712, 22);
            status.ForeColor = Ui.Soft;

            go.Font = Ui.F(15f, "semi");
            go.ForeColor = Ui.PrimaryText;
            update.Font = go.Font;
            update.ForeColor = Color.White;
            update.BackColor = Ui.Green;
            B(update, 24, T + 604, 372, 46);
            B(go, 24, T + 604, 712, 46); // (UpdateState sets where it is)

            donePanel.SetBounds(Ui.S(X0), 0, Ui.S(760), Ui.S(windowHigh));
            donePanel.BackColor = Ui.Back;
            if (donePanel.Visible) BuildDone();
            close.Font = Ui.F(13f);
            close.Outline = true;
            close.ForeColor = Ui.Text;
            BackColor = Ui.Back;
            ResumeLayout(true);
            header.Invalidate();
        }

        // The bar at the side: the mark, the name and the three steps.
        void PaintHeader(object sender, PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
            Color text = Ui.InkText, soft = Ui.InkSoft;
            using (var b = new System.Drawing.Drawing2D.LinearGradientBrush(new Rectangle(0, 0, header.Width, header.Height),
                       Ui.Ink, Color.FromArgb(18, 20, 28), System.Drawing.Drawing2D.LinearGradientMode.Vertical))
                g.FillRectangle(b, 0, 0, header.Width, header.Height);
            Ui.DrawMark(g, header.Width / 2f, Ui.Sf(92), Ui.Sf(40), Ui.Disc, true, true);
            string small = "LibreELEC", big = "HADES";
            Font fs = Ui.F(12f, "semi"), fb = Ui.F(36f, "light");
            float ws = MeasureTracked(g, small, fs, 0.42f), wb = MeasureTracked(g, big, fb, 0.34f);
            Ui.DrawTracked(g, small, fs, soft, (header.Width - ws) / 2f, Ui.Sf(160), 0.42f);
            Ui.DrawTracked(g, big, fb, text, (header.Width - wb) / 2f, Ui.Sf(180), 0.34f);
            Ui.Draw(g, L.T("Installer"), Ui.F(12.5f), new Rectangle(0, Ui.S(236), header.Width, Ui.S(20)), soft,
                                  TextFormatFlags.HorizontalCenter | TextFormatFlags.NoPadding);
            // the steps
            string[] names = { L.T("Image"), Where == Place.Internal ? L.T("Disk") : L.T("Drive"), L.T("Install") };
            int y0 = 300, gap = 84;
            for (int i = 0; i < 3; ++i)
            {
                float cx = Ui.Sf(40), cy = Ui.Sf(y0 + i * gap + 14), d = Ui.Sf(26);
                if (i < 2)
                    using (var pen = new Pen(stepState[i] == 2 ? Color.FromArgb(120, 84, 200, 124) : Color.FromArgb(60, 255, 255, 255), Math.Max(1f, Ui.Sf(1.5f))))
                        g.DrawLine(pen, cx, cy + d / 2f + Ui.Sf(5), cx, cy + Ui.Sf(gap) - d / 2f - Ui.Sf(5));
                var box = new RectangleF(cx - d / 2f, cy - d / 2f, d, d);
                if (stepState[i] == 2)
                {
                    using (var b = new SolidBrush(Color.FromArgb(84, 200, 124))) g.FillEllipse(b, box);
                    using (var pen = new Pen(Ui.Ink, Math.Max(1.6f, Ui.Sf(2f))) { StartCap = System.Drawing.Drawing2D.LineCap.Round, EndCap = System.Drawing.Drawing2D.LineCap.Round, LineJoin = System.Drawing.Drawing2D.LineJoin.Round })
                        g.DrawLines(pen, new[] { new PointF(box.Left + d * 0.27f, box.Top + d * 0.53f), new PointF(box.Left + d * 0.44f, box.Top + d * 0.69f), new PointF(box.Left + d * 0.73f, box.Top + d * 0.33f) });
                }
                else
                {
                    if (stepState[i] == 1) using (var b = new SolidBrush(Ui.Silver)) g.FillEllipse(b, box);
                    else using (var pen = new Pen(Color.FromArgb(110, 255, 255, 255), Math.Max(1f, Ui.Sf(1.4f)))) g.DrawEllipse(pen, box);
                    TextRenderer.DrawText(g, (i + 1).ToString(), Ui.F(12.5f, "semi"), Rectangle.Round(box), stepState[i] == 1 ? Ui.Ink : soft,
                                          TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
                }
                Ui.Draw(g, names[i], Ui.F(15f, "semi"), new Rectangle(Ui.S(66), Ui.S(y0 + i * gap + 3), header.Width - Ui.S(82), Ui.S(24)),
                        stepState[i] == 0 ? soft : text, TextFormatFlags.NoPadding | TextFormatFlags.EndEllipsis);
                Ui.Draw(g, stepSub[i], Ui.F(12f), new Rectangle(Ui.S(66), Ui.S(y0 + i * gap + 26), header.Width - Ui.S(82), Ui.S(34)), soft,
                                      TextFormatFlags.WordBreak | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPadding);
            }
        }

        static float MeasureTracked(Graphics g, string s, Font f, float tracking)
        {
            float w = 0;
            using (var fmt = new StringFormat(StringFormat.GenericTypographic))
                foreach (char ch in s) w += g.MeasureString(ch.ToString(), f, 1000, fmt).Width + tracking * f.Size;
            return w - tracking * f.Size;
        }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            Ui.DarkTitleBar(Handle);
            if (!Ui.FixedScale)
            {
                float now = Ui.WindowScale(Handle);
                if (Math.Abs(now - Ui.Scale) > 0.001f) ScaleChanged(now);
            }
            // the icon of the taskbar and of Alt+Tab, at its own size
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
            language.Text = L.Names[Array.IndexOf(L.Codes, L.Language)] + "  ▾"; // (in its own language, as in the list that it opens)
            restart.Text = L.T("Restart into LibreELEC Hades...");
            restartButton.Text = doneRestart.Text = FirmwareBoot.Title;
            one.Text = L.T("LibreELEC Hades image");
            imageButton.Text = L.T("Choose another...");
            download.Text = L.T("Download...");
            two.Text = L.T("Where do you want it?");
            usb.Text = L.T("On a USB drive (recommended)");
            inside.Text = Native.Uefi ? L.T("On a secondary internal disk")
                                      : L.T("On an internal disk (this PC does not start by UEFI)");
            refresh.Text = L.T("Refresh list");
            beside.Text = L.T("Make room without erasing anything");
            whole.Text = L.T("Use the whole disk (everything is erased)");
            volumeLabel.Text = L.T("Partition to shrink:");
            sizeLabel.Text = L.T("Space for Hades:");
            remove.Text = L.T("Remove LibreELEC Hades from an internal disk...");
            update.Text = L.T("Update LibreELEC Hades  (keeps your settings)");
            close.Text = L.T("Close");
            header.Invalidate();
        }

        // The list of the languages, each by its name in its own language, under the link that names the one in use
        void ShowLanguages()
        {
            if (busy) return; // (the link is only dimmed then, and does nothing: what is done to a disk says all its steps in one language)
            if (languages != null) languages.Dispose();
            languages = LanguageMenu();
            languages.Show(language, new Point(0, 0), ToolStripDropDownDirection.AboveRight);
        }

        ContextMenuStrip languages;

        // (made apart, for the tests)
        public ContextMenuStrip LanguageMenu()
        {
            var menu = new ContextMenuStrip();
            menu.Renderer = new ToolStripProfessionalRenderer(new Ui.MenuColors());
            menu.BackColor = Ui.Surface;
            menu.Font = Ui.F(13f);
            menu.ShowImageMargin = false;
            menu.ShowCheckMargin = true;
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
            L.Language = code;
            ++wordings;
            SetTexts();
            // why each disk that is not offered is not
            Keep keep = Keeping();
            List<string> guarded = Disks.Protected();
            foreach (DiskInfo d in excluded)
                d.Excluded = Disks.Classify(d, Where, plan == null ? 0 : plan.Size, keep, guarded) ?? d.Excluded;
            if (donePanel.Visible)
            {
                BuildDone();
                return; // nothing else is on show, and nothing else will be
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
                float now = (m.WParam.ToInt64() & 0xFFFF) / 96f;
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

        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            if (busy)
            {
                MessageBox.Show(this, L.T("The disk is being worked on. Wait until it finishes: if it is interrupted, the disk is left half done."),
                                Text, MessageBoxButtons.OK, MessageBoxIcon.Information);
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

        // An image downloaded from the releases of LibreELEC Hades (DownloadForm), with the signed list that vouches for it next to it
        void ChooseDownload()
        {
            if (busy) return;
            using (var form = new DownloadForm())
            {
                if (form.ShowDialog(this) != DialogResult.OK || form.ImagePath == null) return;
                SetImage(form.ImagePath);
                LoadDisks();
            }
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

        // What must not be erased, with the image that is chosen now. (The made-up disks of the tests are not
        // those of this PC: what is kept on them is made up with them.)
        Keep Keeping()
        {
            return Test != null ? Test.Keep : Disks.Keeping(imagePath);
        }

        void LoadDisks()
        {
            ++disksLoaded;
            var selected = list.SelectedItem as DiskInfo;
            list.BeginUpdate();
            list.Items.Clear();
            excluded = new List<DiskInfo>();
            try
            {
                Keep keep = Keeping();
                List<string> guarded = Disks.Protected();
                foreach (DiskInfo d in Test != null ? Test.Disks : Disks.List())
                {
                    if (d.Size <= 0) continue; // a card reader with no card in it
                    d.Excluded = Disks.Classify(d, Where, plan == null ? 0 : plan.Size, keep, guarded);
                    d.Kept = Disks.Kept(d, keep); // (an internal disk that is offered may be one that is never erased)
                    if (d.Excluded == null)
                    {
                        PartitionInfo a, b;
                        if (Test == null && Pc.Elevated) d.HasHades = Disks.FindHades(d, out a, out b);
                        list.Items.Add(d);
                    }
                    else excluded.Add(d);
                }
            }
            catch (Exception e)
            {
                Log.Line("disks: " + e);
                status.Text = L.F("The disks of this PC could not be read: {0}", e.Message);
            }
            for (int i = 0; i < list.Items.Count; ++i)
                if (((DiskInfo)list.Items[i]).SameAs(selected)) list.SelectedIndex = i;
            if (list.SelectedIndex < 0 && list.Items.Count == 1 && Where == Place.Usb) list.SelectedIndex = 0;
            list.EndUpdate();
            DiskChanged();
        }

        void DiskChanged()
        {
            volumeBox.Items.Clear();
            var disk = list.SelectedItem as DiskInfo;
            if (disk != null && disk.HasHades) Scan(); // an update changes the boot menus of the image
            // Whether the Hades of that disk has its diagnostics on: until the user sets the box, it says that,
            // so that an update keeps them (UpdateState, which also knows whether the image can turn them on).
            // Read each time a disk is chosen and each time the list is made again.
            diskDiagnostics = false;
            diskSecure = false;
            if (disk != null && disk.HasHades)
            {
                PartitionInfo system, storage;
                if (Test != null) { diskDiagnostics = Test.Diagnostics.Contains(disk); diskSecure = Test.Secure.Contains(disk); }
                else if (Disks.FindHades(disk, out system, out storage))
                {
                    diskDiagnostics = Disks.DiagnosticsOn(disk.Number, system);
                    // (and whether it has its certificate of Secure Boot: the box then starts ticked, and an update keeps it)
                    diskSecure = SbDisk.CertOnDisk(disk.Number, system) != null;
                }
            }
            if (disk != null && Where == Place.Internal)
            {
                // Any NTFS volume of the disk can give room, also the one that this program, the image or
                // the files of the user are on: Windows shrinks it with what it holds, and nothing is erased.
                foreach (PartitionInfo p in disk.Partitions)
                {
                    if (p.Letter == '\0') continue;
                    VolumeInfo v = null;
                    if (Test != null)
                        foreach (VolumeInfo given in disk.Volumes) if (given.Letter == p.Letter) v = given;
                    if (v == null) v = Disks.Volume(p.Letter);
                    if (!v.Ready || v.FileSystem != "NTFS") continue;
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

        void VolumeChanged()
        {
            if (rewording) return;
            var disk = list.SelectedItem as DiskInfo;
            var choice = volumeBox.SelectedItem as VolumeChoice;
            if (disk != null && choice != null && choice.Spare < 0 && plan != null)
            {
                Cursor = Cursors.WaitCursor;
                try
                {
                    char letter = choice.Partition.Letter;
                    if (Test != null) choice.Spare = Test.Spare;
                    // (a disk that holds what must be kept cannot be used whole: it is not told to be)
                    else if (disk.PartitionStyle != 2)
                    {
                        choice.Spare = 0;
                        choice.Problem = disk.Kept == null
                            ? L.T("That disk does not use GPT: it can only be used whole.")
                            : L.T("That disk does not use GPT: no room can be made on it, and it cannot be used whole.");
                    }
                    else if (Disks.Encrypted(letter) == 1)
                    {
                        choice.Spare = 0;
                        choice.Problem = disk.Kept == null
                            ? L.F("{0}: is encrypted with BitLocker: decrypt it first, or use the whole disk.", letter)
                            : L.F("{0}: is encrypted with BitLocker: decrypt it first.", letter);
                    }
                    else
                    {
                        long least;
                        choice.Spare = Operations.Spare(disk.Number, choice.Partition, plan, out least);
                        if (choice.Spare == 0)
                        {
                            string needed = Words.Size(plan.System.Size + Operations.StorageLeast);
                            choice.Problem = L.F(
                                "{0}: cannot give up enough room (at least {1} must be free, and Windows must be able to move it).", letter, needed);
                        }
                    }
                }
                catch (Exception e)
                {
                    Log.Line("spare: " + e);
                    choice.Spare = 0;
                    choice.Problem = L.F("Could not work out how much {0}: can give up ({1})",
                                         choice.Partition.Letter, e.Message);
                }
                Cursor = Cursors.Default;
            }
            if (choice != null && choice.Spare > 0 && plan != null)
            {
                decimal most = Math.Floor((decimal)(choice.Spare - plan.System.Size) / 1073741824m);
                sizeBox.Minimum = 8;
                sizeBox.Maximum = Math.Max(8, most);
                sizeBox.Value = Math.Min(sizeBox.Maximum, 64);
            }
            UpdateState();
        }

        // The serial number is part of what says which disk this is: it is on every row, and in what is asked before it is erased.
        public static string SerialLine(DiskInfo d)
        {
            return d.Serial.Length > 0 ? L.F("Serial number: {0}", d.Serial)
                                       : L.T("Serial number: not reported by this drive");
        }

        void DrawDisk(object sender, DrawItemEventArgs e)
        {
            if (e.Index < 0) return;
            var d = (DiskInfo)list.Items[e.Index];
            bool selected = (e.State & DrawItemState.Selected) != 0;
            Graphics g = e.Graphics;
            g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
            Rectangle r = e.Bounds;
            Color back = selected ? Ui.Pick : Ui.Back;
            Color main = selected ? Ui.PickText : Ui.Text;
            Color soft = selected ? Ui.Blend(Ui.PickText, Ui.Pick, 0.22f) : Ui.Soft;
            Color faint = selected ? Ui.Blend(Ui.PickText, Ui.Pick, 0.42f) : Ui.Faint;
            using (var b = new SolidBrush(back)) g.FillRectangle(b, r);
            if (selected)
                using (var b = new SolidBrush(Ui.FirstLight)) g.FillRectangle(b, r.Left, r.Top, Math.Max(3, Ui.S(4)), r.Height);
            else
                using (var pen = new Pen(Ui.Hair)) g.DrawLine(pen, r.Left + Ui.S(16), r.Bottom - 1, r.Right - Ui.S(16), r.Bottom - 1);
            // a small drawing of the drive: a USB stick, or a disk inside the PC
            float x = r.Left + Ui.Sf(20), y = r.Top + r.Height / 2f;
            using (var pen = new Pen(selected ? main : Ui.Faint, Math.Max(1.5f, Ui.Sf(2f))) { LineJoin = System.Drawing.Drawing2D.LineJoin.Round })
            {
                if (d.Removable)
                {
                    using (var p = Ui.Round(new RectangleF(x, y - Ui.Sf(9), Ui.Sf(26), Ui.Sf(18)), Ui.Sf(3))) g.DrawPath(pen, p);
                    g.DrawRectangle(pen, x + Ui.Sf(26), y - Ui.Sf(5), Ui.Sf(9), Ui.Sf(10));
                }
                else
                {
                    using (var p = Ui.Round(new RectangleF(x, y - Ui.Sf(12), Ui.Sf(34), Ui.Sf(24)), Ui.Sf(4))) g.DrawPath(pen, p);
                    g.DrawLine(pen, x + Ui.Sf(6), y + Ui.Sf(5), x + Ui.Sf(16), y + Ui.Sf(5));
                    using (var b = new SolidBrush(selected ? Ui.FirstLight : Ui.Faint)) g.FillEllipse(b, x + Ui.Sf(26), y + Ui.Sf(3), Ui.Sf(4), Ui.Sf(4));
                }
            }
            int tx = r.Left + Ui.S(72), tw = r.Width - Ui.S(72) - Ui.S(14);
            const TextFormatFlags flags = TextFormatFlags.Left | TextFormatFlags.NoPadding | TextFormatFlags.EndEllipsis | TextFormatFlags.SingleLine;
            Ui.Draw(g, d.Title, Ui.F(15f, "semi"), new Rectangle(tx, r.Top + Ui.S(8), tw, Ui.S(22)), main, flags);
            Ui.Draw(g, d.Detail, Ui.F(13f), new Rectangle(tx, r.Top + Ui.S(29), tw, Ui.S(18)), soft, flags);
            Ui.Draw(g, SerialLine(d), Ui.F(12f), new Rectangle(tx, r.Top + Ui.S(47), tw, Ui.S(16)), faint, flags);
            if ((e.State & DrawItemState.Focus) != 0 && selected)
                using (var pen = new Pen(Color.FromArgb(120, main)) { DashStyle = System.Drawing.Drawing2D.DashStyle.Dot })
                    g.DrawRectangle(pen, r.Left + 2, r.Top + 2, r.Width - 5, r.Height - 5);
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
            MessageBox.Show(this, sb.ToString(), L.T("Disks"), MessageBoxButtons.OK, MessageBoxIcon.Information);
        }

        void UpdateState()
        {
            string name = imagePath == null ? "" : Path.GetFileName(imagePath) + "\r\n";
            Color color = Ui.Text;
            bool usable = false;
            // (what the signed list says comes first: an image whose signature does not hold is never written, whatever its
            // .sha256 says; one that is not signed is written only after its question, AskUnsigned)
            bool signedOk = origin != null && origin.Result == Origin.Verified;
            bool noMatch = origin != null && origin.Result == Origin.NoMatch && (imageState == "ok" || imageState == "unchecked");
            if (noMatch)
            {
                imageLabel.Text = name + (origin.What == Found.Withdrawn
                    ? L.T("A release that LibreELEC Hades has withdrawn: it is not written")
                    : L.T("Not the image that LibreELEC Hades signed: it is not written"));
                color = Ui.Danger;
            }
            else switch (imageState)
            {
                case "ok":
                    imageLabel.Text = name + (signedOk ? L.F("{0}, signed by LibreELEC Hades, and complete",
                                                             Words.Size(plan.Size))
                                                       : L.F("{0}, complete, but not signed by LibreELEC Hades", Words.Size(plan.Size)));
                    color = signedOk ? Ui.Ok : Ui.Warn;
                    usable = true;
                    break;
                case "checking":
                    imageLabel.Text = name + L.T("Checking the image...");
                    break;
                case "unchecked":
                    imageLabel.Text = name + L.F("{0}, not signed, and without its .sha256 file: it cannot be checked", Words.Size(plan.Size));
                    color = Ui.Warn;
                    usable = true;
                    break;
                default:
                    imageLabel.Text = name + ImageTrouble();
                    color = Ui.Danger;
                    break;
            }
            imageLabel.ForeColor = color;

            var disk = list.SelectedItem as DiskInfo;
            var choice = volumeBox.SelectedItem as VolumeChoice;
            bool internalPlace = Where == Place.Internal;
            bool besideMode = internalPlace && beside.Checked;
            options.Visible = !(busy && showSteps);
            stages.Visible = busy && showSteps;
            notice.Visible = !internalPlace;
            beside.Visible = whole.Visible = explain.Visible = internalPlace;
            // (not for a disk that has Hades already: nothing is put next to it, so there is no partition to shrink, and the row of the
            // restart is there instead)
            volumeLabel.Visible = volumeBox.Visible = sizeLabel.Visible = sizeBox.Visible = sizeUnit.Visible =
                besideMode && disk != null && !disk.HasHades;
            // (on a USB drive: when the chosen one has Hades, to make it a normal drive again)
            remove.Visible = internalPlace || (disk != null && disk.HasHades);
            remove.Text = internalPlace ? L.T("Remove LibreELEC Hades from an internal disk...")
                                        : L.T("Remove LibreELEC Hades from this drive...");
            explain.Text = beside.Checked ? BesideText(plan) : WholeText(plan);
            // (as tall as its text: Flow)
            missing.Text = internalPlace ? L.T("Don't see your disk?")
                                         : L.T("Don't see your drive?");

            // the box of Secure Boot: offered when the image can do it; it starts as the Hades of the chosen disk is (ticked when it has its
            // certificate), and then as the user sets it
            bool canSecure = plan != null && plan.SecureState == 1;
            bool wantSecure = canSecure && (secureAsked ?? diskSecure);
            if (Pc.SecureBoot == 1)
                notice.Text = wantSecure
                    ? L.T("This PC has Secure Boot turned on. Hades will start with it, using a key of its own: the first time, a blue " +
                          "screen asks you to accept that key (this installer tells you how when it is done).")
                    : L.T("This PC has Secure Boot turned on. Without the Secure Boot option below Hades does not start. Tick that option " +
                          "(recommended if you use Secure Boot), or, only if you want, turn Secure Boot off in the BIOS and back on afterwards.");
            else if (disk != null && disk.HasHades)
                notice.Text = L.T("This drive already has Hades. \"Update\" replaces only the system and keeps your settings and add-ons. " +
                                  "\"Install from scratch\" erases the whole drive, with everything Hades has stored on it.");
            else
                notice.Text = L.T("The whole drive is erased and is left for Hades alone. Windows and the disks of this PC are not touched. " +
                                  "It is the safest way to try it, and the drive can be taken to another PC.");
            PlaceRestartRow(disk != null && disk.HasHades, internalPlace);

            string problem = null;
            if (busy) problem = null;
            else if (noMatch) problem = OriginText(origin);
            else if (!usable) problem = "";
            else if (list.Items.Count == 0)
                problem = Disks.NothingToOffer(excluded, Where);
            else if (disk == null)
                problem = internalPlace ? L.T("Choose a disk from the list.")
                                        : L.T("Choose a drive from the list.");
            else if (internalPlace && scanning)
                problem = L.T("Reading the image to prepare it for an internal disk...");
            else if (internalPlace && (plan == null || !plan.Scanned)) problem = "";
            else if (wantSecure && (scanning || plan == null || !plan.Scanned))
                problem = L.T("Reading the image to prepare Secure Boot...");
            // (each of these is one line of the window: it has to fit)
            else if (internalPlace && !besideMode && disk.Kept != null)
            {
                problem = disk.Kept.Length > 0
                    ? L.F("That disk cannot be used whole: it holds this program, the image or your files ({0}). Make room on it instead.", disk.Kept)
                    : L.T("That disk cannot be used whole: it holds this program, the image or your files. Make room on it instead.");
            }
            else if (besideMode && disk.HasHades) problem = Operations.AlreadyThere;
            // (a disk that holds what must be kept is not told to be used whole, which it cannot be)
            else if (besideMode && !plan.StorageAnywhere)
                problem = disk.Kept == null
                    ? L.T("This Hades image is older than this option: with it, only the whole disk can be used.")
                    : L.T("This Hades image is older than this option, and that disk cannot be used whole: use another disk.");
            else if (besideMode && choice == null)
                problem = disk.Kept == null
                    ? L.T("That disk has no NTFS partition with a drive letter to take space from: it can only be used whole.")
                    : L.T("That disk has no NTFS partition with a drive letter to take space from, and it cannot be used whole.");
            else if (besideMode && choice.Spare <= 0) problem = choice.Problem ?? "";
            if (!busy && !donePanel.Visible) status.Text = problem ?? "";
            if (besideMode && choice != null && choice.Spare > 0 && problem == null && !busy)
                status.Text = L.F("{0}: can give up to {1}. Hades will use {2} GB for your data and 1 GB for the system.",
                                  choice.Partition.Letter, Words.Size(choice.Spare), sizeBox.Value);

            // a disk that already has Hades: updating it comes first, and installing anew is the other button
            bool has = disk != null && disk.HasHades;
            update.Visible = has;
            update.Enabled = !busy && has && usable && plan != null && plan.Scanned;
            update.BackColor = Ui.Green;
            // (where the two buttons go: Flow)
            go.Text = has ? (!internalPlace ? L.T("Install from scratch  (erases the drive)")
                             : besideMode ? L.T("Make room and install")
                             : L.T("Erase the disk and install from scratch"))
                      : !internalPlace ? L.T("Install LibreELEC Hades on the chosen drive")
                      : besideMode ? L.T("Make room and install LibreELEC Hades on the chosen disk")
                      : L.T("Erase the chosen disk and install LibreELEC Hades");
            go.Enabled = !busy && problem == null;
            go.BackColor = Ui.Primary;
            // (with an image that cannot be used, what is wrong with it is said next to the image)
            if (has && usable && !busy && !donePanel.Visible && (problem == null || problem.Length == 0 || besideMode))
                status.Text = scanning || plan == null || !plan.Scanned
                    ? L.T("Reading the image...")
                    : L.T("This drive already has Hades. Updating replaces the system and keeps your settings and add-ons.");
            imageButton.Enabled = refresh.Enabled = list.Enabled = usb.Enabled = !busy;
            // (the two links stay enabled while a disk is worked on, only dimmed: Windows would draw them in a grey that cannot be
            // read; what they do is refused while busy, SwitchLanguage and StartRemove)
            language.LinkColor = language.VisitedLinkColor = busy ? Ui.TextOffOnInk : Ui.InkSoft;
            restart.LinkColor = restart.VisitedLinkColor = language.LinkColor;
            remove.LinkColor = remove.VisitedLinkColor = busy ? Ui.TextOff : (Ui.Dark ? Ui.WarmText : Color.FromArgb(40, 80, 170));
            download.LinkColor = download.VisitedLinkColor = remove.LinkColor;
            // The box of the diagnostics. An image from before them has no switch to turn on: the box is off
            // and says why. One that has them on already writes them on whatever is asked: the box is on,
            // cannot be changed, and says so. Else it is what the user set it to, and until then what the
            // chosen disk has.
            bool switchable = plan != null && plan.SwitchOffset >= 0;
            bool always = plan != null && plan.SwitchOn;
            if (!busy) diagnostics.Checked = always || (switchable && (diagnosticsAsked ?? diskDiagnostics));
            diagnostics.Enabled = !busy && switchable;
            diagnostics.Text = always
                ? L.T("Save diagnostics there (this image always does)")
                : switchable || plan == null
                ? L.T("Save diagnostics there, to find out why something does not work (see README.txt)")
                : L.T("Save diagnostics there (this image cannot: a more recent one is needed)");
            if (!busy) secureBox.Checked = wantSecure;
            secureBox.Enabled = !busy && canSecure;
            secureBox.Text = plan == null || plan.SecureState == 0
                ? L.T("Start with Secure Boot (if this PC keeps Secure Boot on): checking the image...")
                : canSecure ? L.T("Start with Secure Boot (if this PC keeps Secure Boot on)")
                : L.T("Start with Secure Boot (this image cannot: a more recent one is needed)");
            inside.Enabled = !busy && Native.Uefi;
            beside.Enabled = whole.Enabled = volumeBox.Enabled = sizeBox.Enabled = !busy;
            Flow();

            // where the user is in the three steps: the headings and the bar at the side say it
            bool ready = usable && disk != null && problem == null;
            stepState[0] = usable ? 2 : 1;
            stepState[1] = !usable ? 0 : ready ? 2 : 1;
            stepState[2] = busy ? 1 : ready ? 1 : 0;
            if (donePanel.Visible) stepState[0] = stepState[1] = stepState[2] = 2;
            stepSub[0] = imagePath == null ? "" : Path.GetFileName(imagePath);
            stepSub[1] = disk == null ? (internalPlace ? L.T("Choose a disk") : L.T("Choose a drive")) : disk.Title;
            stepSub[2] = donePanel.Visible ? L.T("Done") : busy ? L.T("Working...")
                         : ready ? L.T("Ready") : "";
            one.SetState(stepState[0]);
            two.SetState(stepState[1]);
            header.Invalidate();
            // Secure Boot needs the image read through, once (where the boot loader and the kernel are)
            if (wantSecure && usable && !busy && plan != null && !plan.Scanned && !scanning) Scan();
        }

        // "Restart into LibreELEC Hades" next to a drive that has Hades: on a USB drive in its notice, which grows to hold it; on a disk
        // inside the PC under its options, where the partition to shrink would be. Off while a disk is worked on.
        void PlaceRestartRow(bool show, bool internalPlace)
        {
            restartRow.Visible = show;
            bool inNotice = show && !internalPlace;
            // (the notice keeps the room of the row under its text; where the row goes, and how tall the notice is: Flow)
            notice.Padding = new Padding(Ui.S(16), Ui.S(8), Ui.S(10), Ui.S(inNotice ? 8 + 46 : 8));
            if (!show) return;
            // (inside the notice, as a control of it: it is drawn over the notice, never under it)
            Control parent = inNotice ? (Control)notice : options;
            if (restartRow.Parent != parent) restartRow.Parent = parent;
            int width = inNotice ? 712 - 16 - 10 : 712;
            restartRow.BackColor = inNotice ? notice.BackColor : Ui.Back;
            R(restartButton, 0, 0, 262, 36);
            R(restartShortcut, 278, 6, width - 278, 24);
            restartButton.Enabled = !busy;
            SetShortcutBox(restartShortcut);
        }

        // Where the options, the boxes under them, the status and the buttons go, and how tall the window is. Each of them goes where
        // LayoutAll put it, or lower where what is above it is taller than it was laid out (a translation longer than the English
        // takes more lines: every text is read whole, in every language), with the same gap to it. A text meant for one line
        // that does not fit there takes the room on its side where there is some, and more lines where not. The boxes, the
        // status and the buttons stay at the foot of the window. The window grows only when it cannot hold it all, and then stays
        // that tall (windowHigh). With the texts of English, all of it is where LayoutAll put it.
        void Flow()
        {
            int T = Top0;
            var disk = list.SelectedItem as DiskInfo;
            bool internalPlace = Where == Place.Internal, has = disk != null && disk.HasHades;
            bool volumes = internalPlace && beside.Checked && disk != null && !has;

            // "Choose another..." as wide as its text, towards the left, with "Download..." under it; the name of the image gives up that room
            B(imageLabel, 24, T + 30, 564, 38);
            B(imageButton, 596, T - 2, 140, 32);
            B(download, 596, T + 36, 140, 22);
            int wide = Ui.ButtonWidth(imageButton);
            if (wide > imageButton.Width)
            {
                int right = imageButton.Right;
                imageButton.SetBounds(right - wide, imageButton.Top, wide, imageButton.Height);
                download.SetBounds(right - wide, download.Top, wide, download.Height);
                imageLabel.Width = Math.Min(imageLabel.Width, imageButton.Left - Ui.S(8) - imageLabel.Left);
            }

            // the options (unscaled, from their top); y: the foot of what is placed so far
            int y;
            if (internalPlace)
            {
                // the two ways side by side, each as wide as its text up to the next one or the edge, and on more lines past that
                R(beside, 2, 0, 330, 24);
                R(whole, 338, 0, 330, 24);
                beside.Width = Ui.Wider(beside.Width, Ui.ToggleWidth(beside), whole.Left - Ui.S(6) - beside.Left);
                whole.Width = Ui.Wider(whole.Width, Ui.ToggleWidth(whole), Ui.S(712) - whole.Left);
                int row = Math.Max(Ui.ToggleHeight(beside, 24), Ui.ToggleHeight(whole, 24));
                beside.Height = whole.Height = Ui.S(row);
                int top = Math.Max(28, row + 4);
                R(explain, 0, top, 712, 102);
                int tall = Ui.Grown(explain, 102, 2000);
                explain.Height = Ui.S(tall);
                y = top + tall;
                if (volumes)
                {
                    int at = Math.Max(138, y + 8);
                    R(volumeLabel, 0, at + 4, 176, 22);
                    R(volumeBox, 178, at, 250, 26);
                    R(sizeLabel, 446, at + 4, 132, 22);
                    R(sizeBox, 580, at + 1, 72, 26);
                    R(sizeUnit, 656, at + 4, 50, 22);
                    // "Space for Hades:" longer than its place goes further left, as far as the list of the partitions lets it,
                    // and on more lines past that (and with it the row)
                    int need = Ui.LabelWidth(sizeLabel);
                    if (need > sizeLabel.Width)
                    {
                        int left = Math.Max(volumeBox.Right + Ui.S(8), sizeLabel.Right - need);
                        sizeLabel.SetBounds(left, sizeLabel.Top, sizeLabel.Right - left, sizeLabel.Height);
                    }
                    int label = Math.Max(Ui.Grown(volumeLabel, 22, 2000), Ui.Grown(sizeLabel, 22, 2000));
                    volumeLabel.Height = sizeLabel.Height = Ui.S(label);
                    y = at + Math.Max(26, 4 + label);
                }
                if (has)
                {
                    int at = Math.Max(134, y + 4);
                    R(restartRow, 0, at, 712, 36);
                    y = at + 36;
                }
            }
            else
            {
                // the notice, as tall as its text, with the row of the restart under the text where the drive has Hades
                int tall = has ? 104 : 60;
                R(notice, 0, 0, 712, tall);
                tall = Ui.Grown(notice, tall, 2000);
                notice.Height = Ui.S(tall);
                if (has) R(restartRow, 16, tall - 46, 712 - 16 - 10, 36);
                y = tall;
            }
            if (internalPlace || has)
            {
                int at = Math.Max(172, y + (internalPlace && has ? 2 : 8));
                R(remove, 0, at, 400, 22);
                y = at + 22;
            }
            int panel = Math.Max(194, y);
            B(options, 24, T + 318, 712, panel);

            // The boxes, the status and the buttons: as laid out, foot = 138 above a margin of 32. A status that takes more lines
            // moves the buttons down into that margin, down to 20; past that the boxes go up, where the options leave room.
            // (the stages take the place of the options while a disk is worked on: then only they count)
            int content = busy && showSteps ? T + 320 + 150 : Math.Max(T + 318 + panel, T + 320 + 150);
            int secure = Ui.ToggleHeight(secureBox, 22), diagnose = Ui.ToggleHeight(diagnostics, 22), says = Ui.Grown(status, 22, 2000);
            int foot = secure + diagnose + 4 + 16 + 2 + says + 4 + 46, more = foot - 138;
            int margin = 32 - Math.Min(12, more);
            // Options that take more room move the boxes down the same way, into the margin down to 20; past that the window grows,
            // with the margin as laid out.
            int boxes = Math.Max(content, windowHigh - 170 - Math.Max(0, more - 12));
            if (boxes + foot + 20 > windowHigh) windowHigh = boxes + foot + margin;
            B(secureBox, 26, boxes, 710, secure);
            B(diagnostics, 26, boxes + secure, 710, diagnose);
            B(bar, 24, boxes + secure + diagnose + 4, 712, 16);
            B(status, 24, boxes + secure + diagnose + 22, 712, says);
            int buttons = boxes + secure + diagnose + 22 + says + 4;
            B(update, 24, buttons, 372, 46);
            B(go, has ? 404 : 24, buttons, has ? 332 : 712, 46);
            Stand();
        }

        // The window at its height (windowHigh), with what goes with it: the bar at the side and its links, and the panel of "done". A
        // window that grew past the foot of its display goes up.
        void Stand()
        {
            var size = new Size(Ui.S(X0 + 760), Ui.S(windowHigh));
            if (ClientSize != size) ClientSize = size;
            if (header.Height != Ui.S(windowHigh))
            {
                header.SetBounds(0, 0, Ui.S(216), Ui.S(windowHigh));
                header.Invalidate(); // (its colour runs from top to foot)
            }
            R(language, 24, windowHigh - 44, 168, 22);
            R(restart, 24, windowHigh - 92, 180, 42);
            donePanel.SetBounds(Ui.S(X0), 0, Ui.S(760), Ui.S(windowHigh));
            if (!Ui.FixedScale && IsHandleCreated && Visible)
            {
                Rectangle area = Screen.FromControl(this).WorkingArea;
                if (Bottom > area.Bottom) Top = Math.Max(area.Top, area.Bottom - Height);
            }
        }

        // A box for the shortcut on the desktop: as the user set it (off until then); ticked, and fixed, when the desktop has that
        // shortcut already. Ticking it makes nothing by itself: the shortcut is made when the PC is restarted with it ticked.
        void SetShortcutBox(CheckBox box)
        {
            bool made = FirmwareBoot.ShortcutMade;
            box.Text = FirmwareBoot.ShortcutText(made);
            box.Checked = made || shortcutWanted;
            box.Enabled = !busy && !made;
        }

        // The question of the restart (FirmwareBoot), from the link, from the button next to the drive or from the last panel. Its box
        // for the shortcut starts as the boxes of the window are, and they show afterwards what it was left at.
        void AskRestart()
        {
            if (busy) return; // (the link is only dimmed then, and the button is off)
            shortcutWanted = FirmwareBoot.Ask(this, false, shortcutWanted);
            SetShortcutBox(restartShortcut);
            SetShortcutBox(doneShortcut);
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

        // failed: asked when the work ends with an error; true when it has dealt with it (nothing more is
        // said then). null: every error is shown.
        void Run(DoWorkEventHandler work, Action<object> done, Func<Exception, bool> failed = null)
        {
            busy = true;
            stages.Permille = 0;
            SetStages(removing);
            UpdateState();
            clock.Restart();
            var worker = new BackgroundWorker();
            worker.WorkerReportsProgress = true;
            worker.ProgressChanged += delegate(object s, ProgressChangedEventArgs e)
            {
                bar.Value = Math.Max(0, Math.Min(1000, e.ProgressPercentage));
                stages.Permille = bar.Value;
                stages.Invalidate();
                status.Text = (string)e.UserState;
            };
            worker.DoWork += work;
            worker.RunWorkerCompleted += delegate(object s, RunWorkerCompletedEventArgs e)
            {
                busy = false;
                showSteps = false;
                removing = false;
                if (e.Error != null)
                {
                    Log.Line("failed: " + e.Error);
                    bar.Value = 0;
                    UpdateState();
                    status.Text = L.T("It was not completed.");
                    if (failed != null && failed(e.Error)) return;
                    MessageBox.Show(this, e.Error.Message, Text, MessageBoxButtons.OK, MessageBoxIcon.Warning);
                    LoadDisks();
                    return;
                }
                Log.Line("done in " + clock.Elapsed.TotalSeconds.ToString("0") + " s");
                done(e.Result);
            };
            current = worker;
            worker.RunWorkerAsync();
        }

        bool removing;           // what is done is removing Hades: its two stages, not those of writing an image

        // The stages that are on show while a disk is worked on, and where in the progress each of them starts (the
        // operations report writing as the first part of the bar, and reading it back as the rest).
        void SetStages(bool removal)
        {
            if (removal)
            {
                stages.Stages = new[] { L.T("Deleting the Hades partitions"),
                                        L.T("Giving the space back, or leaving the disk ready for Windows") };
                stages.Cuts = new[] { 600 };
            }
            else
            {
                stages.Stages = new[] { L.T("Preparing the drive"),
                                        L.T("Checking the image and writing it"),
                                        L.T("Reading it back and comparing it with the image") };
                stages.Cuts = new[] { 50, 600 };
            }
            stages.Warning = L.T("Do not unplug the drive or turn the PC off.");
        }

        BackgroundWorker current;

        void Report(int permille, string text)
        {
            if (current != null) current.ReportProgress(permille, text);
        }

        void Start()
        {
            var disk = list.SelectedItem as DiskInfo;
            if (disk == null || busy || plan == null) return;
            Place place = Where;
            bool besideMode = place == Place.Internal && beside.Checked;
            var choice = volumeBox.SelectedItem as VolumeChoice;
            string image = imagePath;
            ImagePlan chosen = plan;
            bool diagnose = diagnostics.Checked && chosen.SwitchOffset >= 0;
            SbJob secureJob = NewSecureJob(chosen);
            if (!OriginAccepted(secureJob != null)) return;

            if (besideMode)
            {
                if (choice == null || choice.Spare <= 0) return;
                long storage = (long)sizeBox.Value * 1073741824L;
                using (ConfirmForm confirm = AskBeside(disk, choice.Partition.Letter, storage + chosen.System.Size, SecureNote(false)))
                    if (confirm.ShowDialog(this) != DialogResult.OK) return;
                Log.Line("start beside: disk " + disk.Number + " " + disk.Name + ", volume " + choice.Partition.Letter + ", storage " + storage +
                         (secureJob != null ? ", Secure Boot" : ""));
                showSteps = true;
                Run(delegate { Operations.InstallBeside(disk, choice.Partition, storage, chosen, diagnose, Report, secureJob); },
                    delegate { ShowDone(disk, place, false, null, secureJob); });
                return;
            }

            // (the button is off for such a disk, and Operations.InstallWhole looks at the disk again and refuses)
            if (disk.Kept != null) return;
            using (ConfirmForm confirm = AskErase(disk, SecureNote(false)))
                if (confirm.ShowDialog(this) != DialogResult.OK) return;
            Log.Line("start whole " + place + ": disk " + disk.Number + " " + disk.Name + " <- " + image + (secureJob != null ? ", Secure Boot" : ""));
            showSteps = true;
            Run(delegate { Operations.InstallWhole(disk, chosen, place, diagnose, Report, secureJob); },
                delegate { ShowDone(disk, place, false, null, secureJob); });
        }

        void StartUpdate()
        {
            var disk = list.SelectedItem as DiskInfo;
            if (disk == null || busy || plan == null || !plan.Scanned || !disk.HasHades) return;
            Place place = Where;
            ImagePlan chosen = plan;
            bool diagnose = diagnostics.Checked && chosen.SwitchOffset >= 0;
            if (!OriginAccepted(NewSecureJob(chosen) != null)) return;
            // (another drive that is a copy of this one: said before the update, which gives this one identifiers of its own)
            Twin twin = null;
            bool namesAnother = false;
            if (Test == null)
            {
                Cursor = Cursors.WaitCursor;
                try
                {
                    twin = Operations.FindTwin(disk);
                    // (a start menu that names the storage of another drive is no reason not to update: the update writes it again)
                    PartitionInfo system, storage;
                    string why = "";
                    namesAnother = twin == null && Disks.FindHades(disk, out system, out storage) &&
                                   !Disks.OneHades(disk.Number, system, storage, out why);
                    if (namesAnother) Log.Line("update: disk " + disk.Number + ": " + why);
                }
                finally { Cursor = Cursors.Default; }
            }
            using (ConfirmForm confirm = AskUpdate(disk, Path.GetFileName(imagePath), place == Place.Internal && chosen.HidesOtherDisks, SecureNote(true), twin, namesAnother))
                if (confirm.ShowDialog(this) != DialogResult.OK) return;
            RunUpdate(disk, chosen, place, diagnose, imagePath, false, false, twin);
        }

        // Whether the image may be written: one that LibreELEC Hades signed, at once; one that it did not sign (an image of an
        // earlier release, one without SHA256SUMS and SHA256SUMS.sig next to it, a build of one's own), only after its
        // question (AskUnsigned); one whose signature does not hold never (the buttons are off for it). What was decided is
        // in the log.
        bool OriginAccepted(bool secure)
        {
            if (origin == null || origin.Result == Origin.Verified) return origin != null;
            if (origin.Result == Origin.NoMatch) return false;
            using (ConfirmForm ask = AskUnsigned(Path.GetFileName(imagePath), origin, secure))
            {
                bool yes = ask.ShowDialog(this) == DialogResult.OK;
                Log.Line("image not signed (" + origin.Why + "): " + (yes ? "written all the same, as the user typed" : "not written"));
                return yes;
            }
        }

        // The job of Secure Boot of this install or update, from the box (null: the box is off, and nothing changes in what is written)
        SbJob NewSecureJob(ImagePlan chosen)
        {
            if (!secureBox.Checked || chosen == null || chosen.SecureState != 1) return null;
            var job = new SbJob();
            job.Enabled = true;
            return job;
        }

        // What the questions before writing say of Secure Boot ("" when the box is off and the Hades of the disk had none)
        string SecureNote(bool updating)
        {
            bool on = secureBox.Checked && plan != null && plan.SecureState == 1;
            if (!on)
                return updating && diskSecure
                    ? L.T("Secure Boot is turned off for this update: the boot of Hades goes back to the one without Secure Boot, and the PC needs " +
                          "Secure Boot turned off in the BIOS until you update with the option ticked again.")
                    : "";
            return updating && diskSecure
                ? L.T("Secure Boot: GRUB and the kernel are signed again with the key that this Hades already keeps. There is nothing to accept again " +
                      "on the blue screen.")
                : L.T("Secure Boot: the installer makes a key for this PC and, when it is done, shows you a 4-digit code to type on the blue screen " +
                      "of the first start.");
        }

        // take: the system partition is taken from the programs that have it open. Never the first time: a
        // partition that is in use is left as it was, and the user is asked (AskTake). Either they close
        // what has it open and update again, or they have it taken, and the update is done once more.
        void RunUpdate(DiskInfo disk, ImagePlan chosen, Place place, bool diagnose, string image, bool take, bool newKey, Twin twin)
        {
            SbJob secureJob = NewSecureJob(chosen);
            if (secureJob != null) secureJob.AllowNewKey = newKey;
            Log.Line("start update " + place + (take ? ", taking the partition" : "") + ": disk " + disk.Number + " " + disk.Name +
                     " <- " + image + (secureJob != null ? ", Secure Boot" + (newKey ? " with a new key" : "") : ""));
            showSteps = true;
            Run(delegate(object s, DoWorkEventArgs e) { e.Result = Operations.Update(disk, chosen, place, diagnose, Report, take, secureJob, twin); },
                delegate(object result) { ShowDone(disk, place, true, result as DiagKeep, secureJob); },
                delegate(Exception error)
                {
                    var key = error as SecureKeyException;
                    if (key != null)
                    {
                        // nothing was written: either a new key is made if the user wants it, or the update goes on without Secure Boot
                        if (key.Kind == 1)
                        {
                            bool again;
                            using (ConfirmForm ask = new ConfirmForm(L.T("A new Secure Boot key"), false, key.Message,
                                                                    null, L.T("Make a new key and update")))
                                again = ask.ShowDialog(this) == DialogResult.OK;
                            Log.Line("secure boot: the key of the disk is not in its storage: the user " + (again ? "has a new one made" : "does not"));
                            if (again) RunUpdate(disk, chosen, place, diagnose, image, take, true, twin);
                            else LoadDisks();
                            return true;
                        }
                        MessageBox.Show(this, key.Message, Text, MessageBoxButtons.OK, MessageBoxIcon.Warning);
                        LoadDisks();
                        return true;
                    }
                    if (take || !(error is PartitionInUseException)) return false;
                    PartitionInfo system, storage;
                    char letter = Disks.FindHades(disk, out system, out storage) ? system.Letter : '\0';
                    bool wsl = Wsl.Running;
                    bool taken;
                    using (ConfirmForm ask = AskTake(disk, letter, wsl))
                        taken = ask.ShowDialog(this) == DialogResult.OK;
                    Log.Line("the partition is in use (WSL running: " + wsl + "): the user " +
                             (taken ? "has it taken" : "leaves it as it is"));
                    if (taken) RunUpdate(disk, chosen, place, diagnose, image, true, newKey, twin);
                    else LoadDisks();
                    return true;
                });
        }

        // A click on the box of Secure Boot: ticking it opens what it means, in plain words, and only a Yes keeps it ticked.
        void SecureClicked()
        {
            if (busy || plan == null) return;
            if (secureBox.Checked)
            {
                if (!AskSecure())
                {
                    secureAsked = false;
                    secureBox.Checked = false;
                    UpdateState();
                    return;
                }
                secureAsked = true;
            }
            else
            {
                secureAsked = false;
                var disk = list.SelectedItem as DiskInfo;
                if (diskSecure && disk != null && disk.HasHades && SecureAnswer == null)
                    MessageBox.Show(this, SecureNote(true), Text, MessageBoxButtons.OK, MessageBoxIcon.Information);
            }
            UpdateState();
        }

        // For the tests: the answer to the explanation, which cannot be clicked
#pragma warning disable 649 // (set only by the tests, which the published program does not carry: there it stays null)
        public static Func<bool> SecureAnswer;
#pragma warning restore 649

        bool AskSecure()
        {
            if (SecureAnswer != null) return SecureAnswer();
            Cursor = Cursors.WaitCursor;
            Enroll.Look look;
            try { look = Test != null ? Test.Look : LookAtFirmware(); }
            finally { Cursor = Cursors.Default; }
            using (ConfirmForm ask = AskSecureForm(look))
                return ask.ShowDialog(this) == DialogResult.OK;
        }

        // What is read of the PC before the box is ticked: Secure Boot on or off, whether the database of the firmware has a CA of Microsoft for
        // third parties, BitLocker on the drive of Windows. All of it reading.
        public static Enroll.Look LookAtFirmware()
        {
            int locker = -1;
            try
            {
                string drive = Environment.GetEnvironmentVariable("SystemDrive");
                if (!string.IsNullOrEmpty(drive)) locker = Disks.Encrypted(drive[0]);
            }
            catch (Exception) { }
            return Enroll.Examine(new WindowsFirmware(), Pc.SecureBoot, locker);
        }

        public static ConfirmForm AskSecureForm(Enroll.Look look)
        {
            var sb = new StringBuilder();
            // (the points are numbered as they are shown: the ones about BitLocker and the certificate of Microsoft are there only when they apply)
            int n = 0;
            Func<string> next = delegate { return (++n).ToString() + ".  "; };
            if (look != null && look.SecureBoot == 0)
            {
                sb.AppendLine(L.T("Secure Boot is off on this PC now, and Hades starts without this option. Tick it only if you are going to turn " +
                                  "Secure Boot on."));
                sb.AppendLine();
            }
            sb.AppendLine(next() + L.T("The installer makes a key that belongs to this PC alone. It is kept in the Hades storage and nowhere else."));
            sb.AppendLine();
            sb.AppendLine(next() + L.T("What it writes in the firmware of this PC when it finishes: a request of about 1 KB for the boot program of " +
                                       "Hades (shim) to offer that key at the next start of Hades, and a short list with which Hades recognizes its " +
                                       "drive when it starts (about 100 bytes for each drive). Nothing else: it does not change the Secure Boot lists " +
                                       "of the PC (db, KEK, PK, dbx), the boot order or the start of Windows, and nothing of it stays running."));
            sb.AppendLine();
            sb.AppendLine(next() + L.T("The first time Hades starts, a blue screen appears (it is normal). Choose “Enroll MOK”, “Continue”, “Yes”, type " +
                                       "the 4-digit code that this installer shows you when it is done, and choose “Reboot”. It is done once; after " +
                                       "that Hades starts with no questions."));
            if (look != null && look.BitLocker == 1)
            {
                sb.AppendLine();
                sb.AppendLine(next() + L.T("This PC uses BitLocker. Accepting the key does not ask for its recovery key, but changing Secure Boot in " +
                                           "the BIOS can: have your recovery key at hand."));
            }
            sb.AppendLine();
            sb.AppendLine(next() + L.T("When it starts with Secure Boot, the boot program of Hades (it comes from Debian 13) updates, in the firmware, a " +
                                       "list that blocks old Linux boot loaders with known faults (from before February 2025). If this PC has another " +
                                       "Linux with Secure Boot that has not been updated since then, update it first. Windows is not affected."));
            if (look != null && look.ThirdPartyCa == 0)
            {
                sb.AppendLine();
                sb.AppendLine(next() + L.T("The firmware of this PC does not have the Microsoft certificate that Linux boot programs use (“Microsoft " +
                                           "3rd Party UEFI CA”), so Hades will not start with Secure Boot on. In the BIOS look for “Allow Microsoft " +
                                           "3rd Party UEFI CA” or similar, and turn it on."));
            }
            sb.AppendLine();
            sb.Append(L.T("Without this option nothing changes: Hades starts as it always did, and Secure Boot has to be off in the BIOS."));
            return new ConfirmForm(L.T("Start with Secure Boot"), false, sb.ToString(), null,
                                   L.T("Use Secure Boot"));
        }

        // "Remove LibreELEC Hades": a request of this installer to enrol its key that is still waiting in the firmware (Hades was never
        // started to finish it) is offered to be deleted. The key that is enrolled already stays: it is harmless once its storage is gone.
        void AskClearPending()
        {
            try
            {
                var fw = new WindowsFirmware();
                if (!Enroll.Pending(fw)) return;
                bool yes;
                using (ConfirmForm ask = new ConfirmForm(L.T("A request is waiting in the firmware"), false,
                    L.T("This installer asked the firmware to offer the Secure Boot key of Hades on the next start, and Hades was never started to " +
                        "finish it. Delete that request?\r\n\r\nA key that was accepted already stays in the firmware; without the Hades storage " +
                        "nothing can be signed with it any more. README.txt tells how to delete it from the blue screen."),
                    null, L.T("Delete the request")))
                    yes = ask.ShowDialog(this) == DialogResult.OK;
                Log.Line("secure boot: a request of this installer was pending: the user " + (yes ? "deletes it" : "leaves it"));
                if (yes) Log.Line("secure boot: " + Enroll.Clear(fw));
            }
            catch (Exception e) { Log.Line("secure boot: the pending request could not be looked at: " + e.Message); }
        }

        void StartRemove()
        {
            var disk = list.SelectedItem as DiskInfo;
            if (busy) return;
            if (disk == null || !disk.HasHades)
            {
                MessageBox.Show(this, L.T(
                    "In the list, choose the internal disk that has Hades (it says so under its name: \"has LibreELEC Hades\").\r\n\r\n" +
                    "Removing it deletes the Hades partitions and gives their space back to the partition that it came from. " +
                    "If the whole disk was for Hades, it is left empty and ready for Windows."),
                                L.T("Remove LibreELEC Hades"), MessageBoxButtons.OK, MessageBoxIcon.Information);
                return;
            }
            Place place = Where;
            string image = imagePath; // (the image that is chosen is not erased either)
            // (what would be deleted, read before the question, which names it: Uninstall reads it all again, and does nothing
            // when it is not what was said)
            Operations.Removal how;
            PartitionInfo system, storage;
            string storageLabel;
            string refused = Operations.PlanRemoval(disk, image, out how, out system, out storage, out storageLabel);
            if (refused != null)
            {
                MessageBox.Show(this, refused, L.T("Remove LibreELEC Hades"), MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }
            List<string> deleted = RemovalLines(disk, system, storage, how, storageLabel);
            using (ConfirmForm confirm = AskRemove(disk, place == Place.Usb, deleted, how == Operations.Removal.WholeDisk))
                if (confirm.ShowDialog(this) != DialogResult.OK) return;
            if (Test == null) AskClearPending();
            Log.Line("start uninstall: " + place + " disk " + disk.Number + " " + disk.Name + ", " + how + ": partitions " +
                     string.Join(", ", (how == Operations.Removal.WholeDisk ? disk.Partitions : new List<PartitionInfo> { system, storage })
                                           .ConvertAll(delegate(PartitionInfo p) { return "#" + p.Number + " (" + p.Size + " bytes)"; })));
            showSteps = removing = true;
            Run(delegate(object s, DoWorkEventArgs e) { e.Result = Operations.Uninstall(disk, image, Report, place, null, how); },
                delegate(object result)
                {
                    bar.Value = 0;
                    UpdateState();
                    status.Text = (string)result;
                    MessageBox.Show(this, (string)result, Text, MessageBoxButtons.OK, MessageBoxIcon.Information);
                    LoadDisks();
                });
        }

        // The questions before a disk is changed. (Made here, so that the screenshots of the tests show them as they are asked.)

        public static ConfirmForm AskErase(DiskInfo disk, string secureNote = "")
        {
            var sb = new StringBuilder();
            sb.AppendLine(disk.Title).AppendLine(disk.Detail).AppendLine(SerialLine(disk));
            if (disk.UsedBytes > 0)
                sb.AppendLine().AppendLine(L.F("It holds {0} of files, which will be lost.",
                                               Words.Size(disk.UsedBytes)));
            sb.AppendLine().Append(L.T("No other disk of this PC is touched."));
            if (secureNote.Length > 0) sb.AppendLine().AppendLine().Append(secureNote);
            // Translators: what the person types to confirm: a word, or two, in capitals where the language has them; at most 20 characters
            string word = L.T("ERASE");
            return new ConfirmForm(L.T("EVERYTHING on this disk will be ERASED"), true, sb.ToString(), word, L.T("Erase and install"));
        }

        // smaller: how much smaller the partition of that letter will be
        public static ConfirmForm AskBeside(DiskInfo disk, char letter, long smaller, string secureNote = "")
        {
            string details = disk.Title + "\r\n" + SerialLine(disk) + "\r\n\r\n" +
                L.F("Partition {0}: will be made {1} smaller, and the two Hades partitions will be created in the space that frees up.",
                    letter, Words.Size(smaller)) + "\r\n\r\n" +
                L.F("Your files on {0}: are not erased. No other disk is touched.",
                    letter) + "\r\n" +
                L.T("Do not turn the PC off while it lasts.") +
                (secureNote.Length > 0 ? "\r\n\r\n" + secureNote : "");
            return new ConfirmForm(L.F("Make room on {0}: and install LibreELEC Hades", letter),
                                   false, details,
                                   L.T("INSTALL"), L.T("Make room and install"));
        }

        // hidesOthers: the disk is inside the PC and the image hides the other internal disks by itself (the
        // Hades that is replaced may be one that saw them)
        // twin: another connected drive that is a copy of this one, or null; namesAnother: its start menu does not name its storage
        public static ConfirmForm AskUpdate(DiskInfo disk, string imageName, bool hidesOthers = false, string secureNote = "", Twin twin = null, bool namesAnother = false)
        {
            string others = !hidesOthers ? "" : "\r\n\r\n" + L.T(
                "With this version, Hades inside the PC does not see the other NVMe and SATA disks. An entry of its start menu shows " +
                "them, read-only.");
            string details = disk.Title + "\r\n" + SerialLine(disk) + "\r\n\r\n" +
                (twin != null ? twin.Text(disk.ShownName) + "\r\n\r\n" : "") +
                (namesAnother ? L.T("The start menu of this drive names another drive. The update puts that right.") + "\r\n\r\n" : "") +
                L.F("The Hades system on this drive is replaced by the one in the image ({0}).", imageName) + "\r\n\r\n" +
                L.T("Your settings, your add-ons and whatever you have saved in Hades are not touched. No other disk is touched.") + "\r\n\r\n" +
                L.T("The boot partition of Hades (Windows calls it LIBREELEC) is replaced whole: if you put anything there by hand, " +
                    "copy it first. What its diagnostics saved there (the folder hades-diag) is kept: the installer copies it into the " +
                    "new partition, checks it, and says so when it is done.") + "\r\n" +
                L.T("Do not unplug the drive or turn the PC off while it lasts.") +
                others + (secureNote.Length > 0 ? "\r\n\r\n" + secureNote : "");
            // Translators: what the person types to confirm: a word, or two, in capitals where the language has them; at most 20 characters
            string word = L.T("UPDATE");
            return new ConfirmForm(L.T("Update LibreELEC Hades on this drive"), false, details, word, L.T("Update"));
        }

        // The system partition of the Hades that is being updated is open in some program, and Windows did
        // not let it be locked: whether to take it from that program. Nothing is typed: the update was
        // confirmed that way a moment ago. letter: the one that Windows gives the partition ('\0': none).
        // wsl: WSL is running (Wsl.Running), which holds drives open without showing it anywhere.
        public static ConfirmForm AskTake(DiskInfo disk, char letter, bool wsl)
        {
            string details = disk.Title + "\r\n" + SerialLine(disk) + "\r\n\r\n" + (letter == '\0'
                ? L.T("A program has the Hades system partition of this drive open, and Windows does not let it be replaced meanwhile. " +
                      "Nothing has been written.")
                : L.F("A program has the Hades system partition of this drive ({0}:) open, and Windows does not let it be replaced " +
                      "meanwhile. Nothing has been written.", letter)) + "\r\n\r\n";
            // (what WSL does when a partition is taken from it has not been seen: the worst that can be
            // expected is said, as something that may happen)
            if (wsl)
                details += L.T(
                    "WSL (Linux on Windows) is running on this PC. It keeps open the disk drives that were connected when it " +
                    "started, even if nothing there uses them, and closing windows does not change that: it may well be what " +
                    "holds this one. Taking the partition from WSL may leave WSL without its Windows drives until WSL is " +
                    "restarted: if you have work in progress there, finish it first, or close WSL and update again.") + "\r\n\r\n";
            details += L.T(
                "You can close whatever has it open and update again, or let the installer take the partition from those " +
                "programs: what they have open on it stops working for them. Only that partition is taken, the one that is " +
                "replaced whole.\r\n\r\n" +
                "If you are copying something from it right now, cancel and wait for the copy to end.");
            return new ConfirmForm(L.T("Windows is using that partition"), false, details, null,
                                   L.T("Take it and update"));
        }

        // What was found of an image that LibreELEC Hades did not sign, or whose signature does not hold, in one line (the
        // line of the window under the list, for the second; the first sentence of AskUnsigned, for the first)
        public static string OriginText(OriginCheck found)
        {
            string text = OriginWhat(found);
            // (copies of a second download next to it, "SHA256SUMS (1)", were tried too: Release.Check)
            if (found.OtherCopies)
                text = L.Sentences(text, L.T("The other copies of them there (such as SHA256SUMS (1)) are not of this image either."));
            return text;
        }

        static string OriginWhat(OriginCheck found)
        {
            // (what the signed list of releases that "Download..." keeps next to the image says: Channel.CheckCatalog)
            if (found.Catalog)
                switch (found.What)
                {
                    case Found.Withdrawn:
                        return L.F("LibreELEC Hades has withdrawn this release ({0}), most likely for its security: its policy no longer " +
                                   "lets it be installed. Download a newer one.", found.Version);
                    case Found.OtherHash:
                        return L.T("The signed list of releases next to it (hades-releases.json) gives this image another checksum: it " +
                                   "was changed. Download it again.");
                    case Found.NotListed:
                    case Found.NotHashed:
                    case Found.NoList:
                        return L.T("The signed list of releases next to it (hades-releases.json) does not list this image.");
                    default:
                        return L.T("The list of releases next to it (hades-releases.json) does not hold its signature of LibreELEC " +
                                   "Hades. Download the image again.");
                }
            switch (found.What)
            {
                case Found.NoSignature:
                    return L.T("There is no SHA256SUMS.sig next to it.");
                case Found.NoList:
                    return L.T("There is a SHA256SUMS.sig next to it, but no SHA256SUMS.");
                case Found.NotListed:
                case Found.NotHashed:
                    return L.T("The signed SHA256SUMS next to it does not list this image.");
                case Found.NotASignature:
                    return L.T("SHA256SUMS.sig next to it is not a signature of LibreELEC Hades. Download the release again.");
                case Found.OtherKey:
                    return L.T("SHA256SUMS.sig next to it was not made with a key of LibreELEC Hades. Download the release again.");
                case Found.Changed:
                    // (most often a list and a signature of two releases in one folder of downloads)
                    return L.T("SHA256SUMS and SHA256SUMS.sig next to it are not of the same release, or one of them was changed. " +
                               "Put the two of this image's release next to it (download them again, into a folder of their own) " +
                               "and choose it again.");
                case Found.OtherHash:
                    return L.T("The signed SHA256SUMS gives this image another checksum: it was changed. Download it again.");
                default:
                    return L.T("SHA256SUMS or SHA256SUMS.sig next to it cannot be read.");
            }
        }

        // An image that LibreELEC Hades did not sign: written only when the user types a word, after what that means is said.
        // secure: the box of Secure Boot is ticked, so this PC's own key will sign its start.
        public static ConfirmForm AskUnsigned(string imageName, OriginCheck found, bool secure)
        {
            string details = imageName + "\r\n" + OriginText(found) + "\r\n\r\n" + L.T(
                "LibreELEC Hades signs the list of the files of each release (SHA256SUMS, with its signature SHA256SUMS.sig), " +
                "and this installer checks it with the keys of LibreELEC Hades. This image has no such signature, so nothing " +
                "says who made it.\r\n\r\n" +
                "If you downloaded it from the release page of LibreELEC Hades, cancel, put SHA256SUMS and SHA256SUMS.sig of the " +
                "same release next to it, and choose it again, or download it with \"Download...\" in this window. Releases " +
                "before 1.2.3 have no signature.\r\n\r\n" +
                "Write it anyway only if you trust where it comes from, such as an image you built yourself.");
            if (secure)
                details += "\r\n\r\n" + L.T("Secure Boot is ticked: this PC's own key will sign the start of this image, so the PC will trust it.");
            // Translators: what the person types to confirm: a word, or two, in capitals where the language has them; at most 20 characters
            string word = L.T("UNSIGNED");
            return new ConfirmForm(L.T("This image is not signed by LibreELEC Hades"), true, details, word, L.T("Use this image"));
        }

        // The partitions that removing Hades deletes, one line each (its number, its size and its label), as the question names
        // them: the two of Hades; with the whole disk erased (WholeDisk), every partition on it. storageLabel: that of the file
        // system of the storage ("" or null: none is shown but "ext4").
        public static List<string> RemovalLines(DiskInfo disk, PartitionInfo system, PartitionInfo storage, Operations.Removal how,
                                                string storageLabel)
        {
            var lines = new List<string>();
            foreach (PartitionInfo p in disk.Partitions)
            {
                if (how != Operations.Removal.WholeDisk && p != system && p != storage) continue;
                string label;
                if (p == system) label = Disks.HadesLabel;
                else if (p == storage) label = string.IsNullOrEmpty(storageLabel) ? "ext4" : storageLabel + " (ext4)";
                // Translators: in the question before Hades is taken off a disk, what is said of a partition of Windows that holds no files
                else if (p.GptType == Disks.ReservedType) label = L.T("reserved by Windows, no files");
                else label = "";
                if (p.Letter != '\0') label += " (" + p.Letter + ":)";
                // Translators: one partition that removing Hades deletes: {0} its number, {1} its size, {2} its label
                lines.Add(L.F("Partition {0}: {1}, {2}", p.Number, Words.Size(p.Size), label));
            }
            return lines;
        }

        // usb: a USB drive, which is then left as a normal drive. deleted: the partitions that go (RemovalLines; null: not named);
        // whole: the whole disk is erased.
        public static ConfirmForm AskRemove(DiskInfo disk, bool usb = false, List<string> deleted = null, bool whole = false)
        {
            // Translators: what the person types to confirm: a word, or two, in capitals where the language has them; at most 20 characters
            string word = L.T("REMOVE");
            string named = "";
            if (deleted != null && deleted.Count > 0)
                named = "\r\n\r\n" + (whole ? L.T("The whole disk is erased, with these partitions:")
                                            : L.T("These partitions are deleted:")) +
                        "\r\n" + string.Join("\r\n", deleted.ConvertAll(delegate(string line) { return "•  " + line; }).ToArray());
            if (usb)
                return new ConfirmForm(L.T("Remove LibreELEC Hades from this drive"), true,
                                       disk.Title + "\r\n" + SerialLine(disk) + named + "\r\n\r\n" + L.T(
                    "LibreELEC Hades is removed from this drive, with everything it has stored (settings, add-ons). A drive with nothing " +
                    "else on it is erased and left as a normal USB drive: one empty exFAT volume, which Windows, Mac and most TVs can " +
                    "read. Another partition that you made on it is not touched.\r\n\r\nNo other disk of this PC is touched."),
                                       word, L.T("Remove LibreELEC Hades"));
            string details = disk.Title + "\r\n" + SerialLine(disk) + named + "\r\n\r\n" + L.T(
                "The Hades partitions on this disk are deleted, with everything Hades has stored (settings, add-ons).\r\n\r\n" +
                "If Hades shares the disk with your files, they are not touched and their partition gets the space back. " +
                "If the whole disk was for Hades, it is left empty and ready for Windows.");
            return new ConfirmForm(L.T("Remove LibreELEC Hades from this disk"), true, details, word, L.T("Remove LibreELEC Hades"));
        }

        // What the last panel says: that it is done, how to start it, and what the entries of the start menu of Hades do.
        // It is made again when the language or the scale changes.
        void BuildDone()
        {
            DiskInfo disk = doneDisk;
            if (disk == null) return;
            Place place = donePlace;
            bool updated = doneUpdated;
            string name = disk.ShownName;
            for (int i = donePanel.Controls.Count - 1; i >= 0; --i)
            {
                Control c = donePanel.Controls[i];
                if (c == close || c == doneRestart || c == doneShortcut) continue;
                donePanel.Controls.RemoveAt(i);
                c.Dispose();
            }
            int W = 696, x = 32, y = 24;
            Func<string, float, string, Color, Label> text = delegate(string t, float size, string kind, Color color)
            {
                var l = new Label();
                l.Text = t;
                l.Font = Ui.F(size, kind);
                l.ForeColor = color;
                l.BackColor = Ui.Back;
                donePanel.Controls.Add(l);
                return l;
            };
            // the check, and what is done
            var badge = new Panel();
            badge.BackColor = Ui.Back;
            R(badge, x, y, 48, 48);
            badge.Paint += delegate(object s, PaintEventArgs e)
            {
                e.Graphics.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
                float d = Ui.Sf(46);
                using (var b = new SolidBrush(Ui.Ok)) e.Graphics.FillEllipse(b, 1, 1, d, d);
                using (var pen = new Pen(Color.White, Math.Max(2f, Ui.Sf(3.2f))) { StartCap = System.Drawing.Drawing2D.LineCap.Round, EndCap = System.Drawing.Drawing2D.LineCap.Round, LineJoin = System.Drawing.Drawing2D.LineJoin.Round })
                    e.Graphics.DrawLines(pen, new[] { new PointF(1 + d * 0.27f, 1 + d * 0.53f), new PointF(1 + d * 0.43f, 1 + d * 0.68f), new PointF(1 + d * 0.74f, 1 + d * 0.34f) });
            };
            donePanel.Controls.Add(badge);
            Label head = text(updated ? L.T("LibreELEC Hades is updated")
                                      : L.T("LibreELEC Hades is installed"), 21f, "semi", Ui.Text);
            R(head, x + 64, y - 2, W - 64 - 140, 30);
            Label sub = text(updated ? L.F("On {0}, with your settings as they were. Checked by reading back what was written.", name)
                                     : L.F("On {0}. Checked by reading back what was written.", name),
                             13f, "", Ui.Soft);
            R(sub, x + 64, y + 30, W - 64 - 140, 40);
            y += 76;
            string diag = updated && doneDiag != null ? doneDiag.Text() : "";
            // (and what became of the choices of the old boot menus: BootMenus)
            string boot = updated && doneDiag != null && doneDiag.Boot != null ? doneDiag.Boot.Text() : "";
            if (boot.Length > 0) diag = L.Sentences(boot, diag);
            if (diag.Length > 0)
            {
                Label d = text(diag, 12.5f, "", Ui.Soft);
                int h = TextRenderer.MeasureText(diag, d.Font, new Size(Ui.S(W), 0), TextFormatFlags.WordBreak).Height;
                d.SetBounds(Ui.S(x), Ui.S(y), Ui.S(W), h + Ui.S(2));
                y += (int)Math.Ceiling(h / Ui.Scale) + 8;
            }

            // Secure Boot: the code of the blue screen of the first start, and the steps
            if (doneSecure != null && doneSecure.Enabled)
            {
                y += 6;
                bool coded = doneSecure.Code != null, kept = doneSecure.KeyKept;
                Label sbHead = text(kept ? L.T("Secure Boot: nothing to accept again")
                                         : coded ? L.T("Secure Boot: one step the first time")
                                                 : L.T("Secure Boot: accept the key on the first start"),
                                    15f, "semi", Ui.Text);
                R(sbHead, x, y, W, 24);
                y += 30;
                string how3 = kept
                    ? L.T("This Hades keeps its key: GRUB and the kernel were signed again with it, and the PC already accepts it.")
                    : coded
                    ? L.T("The first time Hades starts, a blue screen appears. Choose “Enroll MOK”, “Continue”, “Yes”, type this code and choose " +
                          "“Reboot”. It is asked only once. Keep the code until then.")
                    : L.T("This PC did not take the request that makes the blue screen offer the key by itself. On the first start choose " +
                          "“Enroll key from disk”, the disk of Hades, the file HADES-SB.CER, then “Continue”, “Yes” and “Reboot”. No code is asked for.");
                if (coded)
                {
                    Label code = text(string.Join(" ", System.Linq.Enumerable.Select(doneSecure.Code.ToCharArray(), c => c.ToString())),
                                      30f, "semi", Ui.Text);
                    code.BackColor = Ui.Surface;
                    code.TextAlign = ContentAlignment.MiddleCenter;
                    R(code, x, y, 168, 56);
                    Label steps = text(how3, 12.5f, "", Ui.Soft);
                    R(steps, x + 184, y - 2, W - 184, 62);
                    y += 62;
                }
                else
                {
                    Label steps = text(how3, 12.5f, "", Ui.Soft);
                    int h = TextRenderer.MeasureText(how3, steps.Font, new Size(Ui.S(W), 0), TextFormatFlags.WordBreak).Height;
                    steps.SetBounds(Ui.S(x), Ui.S(y), Ui.S(W), h + Ui.S(2));
                    y += (int)Math.Ceiling(h / Ui.Scale) + 6;
                }
                // the secret of the drive could not be written, and this PC lists other drives: the first start asks (DriveSecret.Result)
                if (doneSecure.Drive != null && doneSecure.Drive.WillAsk)
                {
                    string asks = L.T("The first time Hades starts with Secure Boot, it may ask whether this drive is yours. If it is, press Enter " +
                                      "(or the power button once).");
                    Label ask = text(asks, 12.5f, "", Ui.Soft);
                    int h = TextRenderer.MeasureText(asks, ask.Font, new Size(Ui.S(W), 0), TextFormatFlags.WordBreak).Height;
                    ask.SetBounds(Ui.S(x), Ui.S(y), Ui.S(W), h + Ui.S(2));
                    y += (int)Math.Ceiling(h / Ui.Scale) + 6;
                }
            }

            // how to start it
            y += 8;
            Label how = text(L.T("How to start it"), 15f, "semi", Ui.Text);
            R(how, x, y, W, 24);
            y += 32;
            // ... from here, with the box for a shortcut on the desktop (FirmwareBoot); and by hand, the cards
            R(doneRestart, x, y, 262, 36);
            R(doneShortcut, x + 278, y + 6, W - 278, 24);
            SetShortcutBox(doneShortcut);
            y += 36 + 12;
            int cw = (W - 24) / 3;
            string[] titles =
            {
                L.T("Restart the PC"),
                L.T("Open the boot menu"),
                place == Place.Usb ? L.T("Choose the USB drive") : L.T("Choose the disk")
            };
            string[] bodies =
            {
                place == Place.Usb ? L.T("Leave the drive plugged in.") : L.T("Nothing else to do first."),
                L.T("As soon as it turns on, press the key of the boot menu several times."),
                place == Place.Usb ? L.T("The entry that says UEFI.")
                                   : L.F("{0}, not \"Windows Boot Manager\".", name)
            };
            // (a title or a text that a translation makes longer makes its card taller, and the three stay as tall as each other)
            var cards = new StepCard[3];
            int cardHigh = 116;
            for (int i = 0; i < 3; ++i)
            {
                var card = new StepCard();
                card.Number = i + 1;
                card.Title = titles[i];
                card.Body = bodies[i];
                R(card, x + i * (cw + 12), y, cw, 116);
                donePanel.Controls.Add(card);
                cards[i] = card;
                cardHigh = card.Needed(cardHigh);
            }
            foreach (StepCard card in cards) card.Height = Ui.S(cardHigh);
            y += cardHigh + 10;
            var chips = new Chips();
            chips.Items = new[] { "ASUS  F8", "MSI  F11", "Gigabyte  F12", "ASRock  F11", L.T("Laptops  F12 / Esc") };
            chips.BackColor = Ui.Back;
            R(chips, x, y, W, 32);
            int chipH;
            using (Graphics g = chips.CreateGraphics()) chipH = chips.Flow(g, null);
            chips.Height = chipH;
            donePanel.Controls.Add(chips);
            y += (int)Math.Ceiling(chipH / Ui.Scale) + 12;
            if (!updated)
            {
                var first = new Callout();
                // (an image with hades-bootnext restarts into itself on UEFI; an older one, or a start by BIOS, goes by the boot order)
                first.Text = L.T("The first time, Hades prepares its space and restarts by itself; if Windows starts, choose Hades again.");
                first.Font = Ui.F(13f);
                first.ForeColor = Ui.Dark ? Ui.Text : Color.FromArgb(70, 50, 10);
                first.BackColor = Ui.CalloutBack;
                first.Bar = Ui.CalloutBar;
                first.Padding = new Padding(Ui.S(16), Ui.S(5), Ui.S(8), Ui.S(4));
                first.TextAlign = ContentAlignment.MiddleLeft;
                R(first, x, y, W, 30);
                // (a translation longer than the English goes on to more lines, and everything under it goes down)
                int high = Ui.Grown(first, 30, 120);
                first.Height = Ui.S(high);
                donePanel.Controls.Add(first);
                y += high + 14;
            }

            // what the entries of its menu do (the words of the menu itself; as the image says it)
            Label menu = text(L.T("What each entry of the Hades menu does"), 15f, "semi", Ui.Text);
            R(menu, x, y, W, 24);
            y += 30;
            bool hides = plan != null && plan.HidesOtherDisks;
            var rows = new List<string[]>();
            rows.Add(new[] { L.T("Run (recommended)"),
                             hides ? L.T("The normal start. The other NVMe and SATA disks stay hidden.")
                                   : L.T("The normal start.") });
            if (hides)
                rows.Add(new[] { L.T("Run (internal disks read-only)"),
                                 L.T("Like Run, and shows the internal disks, mounted read-only.") });
            rows.Add(new[] { "Live", L.T("Settings and add-ons stay in memory only, gone at power off.") });
            rows.Add(new[] { "Installer", L.T("Installs Hades on a disk you choose, erasing it. Asks twice first.") });
            foreach (string[] row in rows)
            {
                Label a = text(row[0], 13f, "semi", Ui.Text);
                R(a, x + 8, y, 230, 22);
                Label b = text(row[1], 13f, "", Ui.Soft);
                R(b, x + 244, y, W - 244, 22);
                // (as the callout above: a longer translation makes the row taller)
                int high = Math.Max(Ui.Grown(a, 22, 88), Ui.Grown(b, 22, 88));
                a.Height = b.Height = Ui.S(high);
                y += high + 4;
            }
            y += 10;

            // the rest
            var sb = new StringBuilder();
            sb.AppendLine(L.T("To go back to Windows, shut Hades down and turn the PC on without pressing anything."));
            if (Pc.SecureBoot == 1 && !(doneSecure != null && doneSecure.Enabled))
                sb.AppendLine(L.T("Secure Boot is turned on in this PC: Hades will not start until it is turned off in the BIOS. Turn it back on whenever you want to play something that requires it."));
            if (place == Place.Usb)
                sb.Append(L.T("If Windows says that a drive has to be formatted, press Cancel: it is the part of Hades, which Windows cannot read."));
            else
            {
                sb.AppendLine(L.T("To remove it: open this program, choose \"internal disk\", the disk, and \"Remove LibreELEC Hades\"."));
                sb.Append(L.T("If you ever reinstall Windows, unplug this disk first, or Windows may put its own startup files on it."));
            }
            Label notes = text(sb.ToString().TrimEnd(), 12.5f, "", Ui.Soft);
            R(notes, x, y, W, 100);
            int noteHigh = Ui.Grown(notes, 1, 2000); // (the height of its text)
            notes.Height = Ui.S(Math.Max(100, noteHigh));
            R(close, 598, 30, 130, 38);
            close.BringToFront();
            // (the window grows where a translation makes all of this taller than the window: Stand)
            windowHigh = Math.Max(windowHigh, y + noteHigh + 16);
            Stand();
        }

        // diag: what became of the folder hades-diag in an update
        public void ShowDone(DiskInfo disk, Place place, bool updated, DiagKeep diag = null, SbJob secure = null)
        {
            doneSecure = secure;
            doneDisk = disk;
            donePlace = place;
            doneUpdated = updated;
            doneDiag = diag;
            done = true;
            foreach (Control c in Controls)
                if (c != donePanel && c != header && c.Top >= donePanel.Top)
                {
                    if (c.Visible) doneHid.Add(c);
                    c.Visible = false;
                }
            language.LinkColor = language.VisitedLinkColor = Ui.InkSoft;
            donePanel.Visible = true;
            BuildDone();
            donePanel.BringToFront();
            // the steps of the bar at the side: all done (UpdateState is not called: it would put back what is hidden)
            stepState[0] = stepState[1] = stepState[2] = 2;
            stepSub[2] = L.T("Done");
            one.SetState(2);
            two.SetState(2);
            header.Invalidate();
        }

        // The panel of "done" goes: what it hid comes back, and what was skipped while it was on show is done now (the list of
        // disks again where a device came or went, else the state of what is chosen). Nothing in this window takes the panel
        // away yet (its button closes the window); this is the one way to do it.
        public void HideDone()
        {
            if (!done) return;
            done = false;
            donePanel.Visible = false;
            foreach (Control c in doneHid) c.Visible = true;
            doneHid.Clear();
            bool devices = doneSkippedDevices;
            doneSkippedDevices = doneSkippedState = false;
            if (devices) LoadDisks();
            else UpdateState();
            list.Invalidate();
        }

        // For the screenshots of the tests: disks that are not those of this PC.
#pragma warning disable 649 // (set only by the tests, which the published program does not carry: there Test stays null)
        public sealed class TestData
        {
            public List<DiskInfo> Disks = new List<DiskInfo>();
            public Keep Keep = new Keep(); // what must not be erased, on those disks
            public long Spare;
            public List<DiskInfo> Diagnostics = new List<DiskInfo>(); // those whose Hades has its diagnostics on
            public List<DiskInfo> Secure = new List<DiskInfo>();      // those whose Hades has its certificate of Secure Boot
            public Enroll.Look Look = new Enroll.Look();               // what the PC says (BitLocker, the CA of Microsoft)
        }
        public static TestData Test;
#pragma warning restore 649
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
        public bool DoneWaits { get { return doneSkippedDevices || doneSkippedState; } }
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
