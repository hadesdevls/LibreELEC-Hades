// LibreELEC Hades installer for Windows: the page where a person leaves answered what Hades asks the first time that it starts. What is typed
// here is checked, kept and written in Setup.cs.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Windows.Forms;

namespace Hades.Installer
{
    sealed class SetupPage : ToolPage
    {
        const int Half = (Whole - 16) / 2, Side = 20, Inner = Half - 2 * Side;
        readonly Say about = new Say(), older = new Say(), net = new Say(), netNote = new Say();
        readonly Box first = new Box(), wifi = new Box();
        readonly Choice languages = new Choice(), zones = new Choice();
        readonly ComboBox language, zone;
        readonly PillButton here = new PillButton(), empty = new PillButton(), ok = new PillButton();
        readonly Field name = new Field(false, Setup.NameMost), wifiName = new Field(false, 32), wifiKey = new Field(true, Setup.WifiKeyMost),
                       sharingKey = new Field(true, Setup.SharingKeyMost);
        readonly ThemedCheck sharing = new ThemedCheck();
        readonly FactRow travels = new FactRow();
        bool filling;       // the page shows what there is: nobody is typing

        public SetupPage(MainForm of) : base(of, true)
        {
            language = languages.Box;
            zone = zones.Box;
            foreach (Choice c in new[] { languages, zones })
            {
                c.Box.Items.Add("");
                c.Chosen = Take;
            }
            for (int i = 0; i < Setup.Languages.GetLength(0); ++i) language.Items.Add(Setup.Languages[i, 1]);
            foreach (string z in Zones.All) zone.Items.Add(Zones.Shown(z));
            foreach (Field f in new[] { name, wifiName, wifiKey, sharingKey }) f.Typed = Take;
            sharing.CheckedChanged += delegate { Take(); };
            here.Outline = empty.Outline = true;
            here.Sign = "pc";
            here.Click += delegate { Answers.FromThisPc(); Show(Answers); Take(); };
            empty.Click += delegate { Show(new Setup()); Take(); language.Focus(); };
            ok.Click += delegate { Of.Go(Page.Install); };
            first.Controls.AddRange(new Control[] { languages, zones, here, name, sharing, sharingKey });
            wifi.Controls.AddRange(new Control[] { net, netNote, wifiName, wifiKey, travels });
            Controls.AddRange(new Control[] { about, older, first, wifi, empty, ok });
        }

        Setup Answers { get { return Of.Answers; } }

        protected override Page From { get { return Page.Options; } }
        public override Control First { get { return language; } }

        public override void Words()
        {
            base.Words();
            Title.Text = L.T("Leave it ready");
            about.Text = L.T("What you choose here, Hades puts in place in its first start and does not ask you. What you leave empty, it asks on the TV. " +
                             "It is for a new installation: an update keeps what your Hades has.");
            older.Text = Setup.TooOld;
            languages.Words(L.T("Language of Hades"));
            zones.Words(L.T("Time zone"));
            filling = true;
            int l = language.SelectedIndex, z = zone.SelectedIndex;
            language.Items[0] = zone.Items[0] = L.T("Ask me on the TV");
            language.SelectedIndex = Math.Max(0, l);
            zone.SelectedIndex = Math.Max(0, z);
            filling = false;
            here.Text = L.T("The ones of this PC");
            name.Words(L.T("Its name on your network"), L.T("Letters, digits and hyphens, with no spaces: living-room"));
            sharing.Text = L.T("Share its folders on your network");
            sharing.Detail = L.T("To put films on it from another PC");
            sharingKey.Words(L.T("Password to get in"), L.T("From 8 to 32 letters, digits, dots and hyphens. Empty: Hades makes one and shows it to you."));
            string wifi = L.T("Wi-Fi");
            net.Text = char.ToUpperInvariant(wifi[0]) + wifi.Substring(1);
            netNote.Text = L.T("With a network cable, leave it empty.");
            wifiName.Words(L.T("Name of the network"), L.T("Just as your router gives it. This program does not read the networks that are saved on this PC."));
            wifiKey.Words(L.T("Password"), L.T("From 8 to 63 letters, digits and signs, without accents. Empty: the network has no password."));
            travels.Tell("shield", L.T("Where this is saved"),
                         L.T("Only onto the drive of Hades, which uses it in its first start and then deletes it. As on any PC, the drive keeps the password of " +
                             "the Wi-Fi: whoever has it in hand could read it."), false);
            empty.Text = L.T("Clear the fields");
            ok.Text = L.T("Done");
        }

        public override void Shown()
        {
            Show(Answers);
            Of.AnswersChanged(); // (the image is read through, where it has not been: whether it takes this)
            State();
        }

        public override void Gone()
        {
            base.Gone();
            Of.AnswersChanged();
        }

        void Show(Setup s)
        {
            filling = true;
            language.SelectedIndex = 0;
            for (int i = 0; i < Setup.Languages.GetLength(0); ++i) if (Setup.Languages[i, 0] == s.Language) language.SelectedIndex = i + 1;
            zone.SelectedIndex = 1 + Array.IndexOf(Zones.All, s.TimeZone);
            name.Value = s.Name;
            wifiName.Value = s.WifiName;
            wifiKey.Value = s.WifiKey;
            sharing.Checked = s.Sharing;
            sharingKey.Value = s.SharingKey;
            filling = false;
        }

        // What the page has is what was answered
        void Take()
        {
            if (filling) return;
            Answers.Language = language.SelectedIndex <= 0 ? null : Setup.Languages[language.SelectedIndex - 1, 0];
            Answers.TimeZone = zone.SelectedIndex <= 0 ? null : Zones.All[zone.SelectedIndex - 1];
            Answers.Name = name.Value;
            Answers.WifiName = wifiName.Value;
            Answers.WifiKey = wifiKey.Value;
            Answers.Sharing = sharing.Checked;
            Answers.SharingKey = sharingKey.Value;
            State();
        }

        void State()
        {
            name.Wrong = !Answers.NameFits;
            wifiName.Wrong = !Answers.WifiNameFits;
            wifiKey.Wrong = !Answers.WifiKeyFits;
            sharingKey.Wrong = !Answers.SharingKeyFits;
            sharingKey.Enabled = Answers.Sharing;
            ok.Enabled = Answers.Fits;
            empty.Enabled = Answers.Any;
        }

        public override int Arrange(int high)
        {
            older.Visible = Of.TakesAnswers == false;
            int y = Head(Whole) + 6;
            about.Font = older.Font = Ui.F(16f);
            about.ForeColor = Ui.Soft;
            older.ForeColor = Ui.WarmText;
            y = MainForm.T(about, 0, y, Whole, 22) + 12;
            if (older.Visible) y = MainForm.T(older, 0, y, Whole, 22) + 12;

            first.BackColor = wifi.BackColor = sharing.BackColor = Ui.Surface;
            const int part = (Inner - 16) / 2;
            int at = 16 + Math.Max(languages.Arrange(Side, 16, part), zones.Arrange(Side + part + 16, 16, part)) + 10;
            here.Font = Ui.F(15.5f, "medium");
            MainForm.R(here, Side, at, Inner, 42);
            at += 42 + 16;
            at += name.Arrange(Side, at, Inner) + 12;
            sharing.Font = Ui.F(16f, "medium");
            MainForm.R(sharing, Side, at, Inner, 10);
            int tall = sharing.Needed(54);
            MainForm.R(sharing, Side, at, Inner, tall);
            at += tall + 8;
            at += sharingKey.Arrange(Side, at, Inner) + 16;

            net.Font = Ui.F(19f, "medium");
            net.ForeColor = Ui.Text;
            netNote.Font = Ui.F(15f);
            netNote.ForeColor = Ui.Faint;
            int to = MainForm.T(net, Side + 4, 14, Inner - 8, 26);
            to = MainForm.T(netNote, Side + 4, to, Inner - 8, 20) + 12;
            to += wifiName.Arrange(Side, to, Inner) + 12;
            to += wifiKey.Arrange(Side, to, Inner) + 16;
            MainForm.R(travels, Side, to, Inner, 10);
            tall = travels.Needed();
            MainForm.R(travels, Side, to, Inner, tall);
            to += tall + 16;

            int foot = 48, most = Math.Max(at, to), room = Math.Max(most, high - y - 14 - foot);
            MainForm.R(first, 0, y, Half, room);
            MainForm.R(wifi, Half + 16, y, Half, room);
            y += room + 14;
            ok.Font = empty.Font = Ui.F(17f, "medium");
            ok.BackColor = Ui.Primary;
            ok.ForeColor = Ui.PrimaryText;
            int yes = Math.Max(170, (int)(Ui.ButtonWidth(ok) / Ui.Scale) + 1), no = Math.Max(150, (int)(Ui.ButtonWidth(empty) / Ui.Scale) + 1);
            MainForm.R(ok, Whole - yes, y, yes, foot);
            MainForm.R(empty, Whole - yes - 12 - no, y, no, foot);
            return y - room + most + foot;
        }
    }
}
