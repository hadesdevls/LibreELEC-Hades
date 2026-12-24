// LibreELEC Hades installer for Windows: the window (MainForm), where each thing goes.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Drawing;
using System.Windows.Forms;

namespace Hades.Installer
{
    // Where each thing goes and how it is drawn
    sealed partial class MainForm
    {
        // Every number is in pixels of a display at 100 % and goes through Ui.S: this is run again when the window is moved to a
        // display of another scale.
        const int WindowWidth = 1112, WindowHeight = 688, RailWidth = 124, Edge = 22, Left0 = RailWidth + Edge,
                  Main = 610, Between = 16, Side = 318; // (the content: what is asked, and the black panel)
        internal const int Whole = Main + Between + Side;
        // How tall the window is: WindowHeight, or more where a translation needs it (Flow, BuildDone). It stays so for the language
        // and the scale (LayoutAll and SetTexts start it again), so that the window does not jump as the choices change.
        int windowHigh = WindowHeight;
        bool made;               // the window has its texts and its image: only from then on is it worth laying it out

        internal static void R(Control c, int x, int y, int w, int h) { c.SetBounds(Ui.S(x), Ui.S(y), Ui.S(w), Ui.S(h)); }

        // how tall a text is at that width (never less than least)
        static int Tall(Say text, int w, int least)
        {
            return Math.Max(least, (int)Math.Ceiling(Ui.TextHeight(text, Ui.S(w)) / Ui.Scale));
        }

        // a text as tall as it is at that width (never less than least); its foot
        internal static int T(Say text, int x, int y, int w, int least = 0)
        {
            int tall = Tall(text, w, least);
            text.SetBounds(Ui.S(x), Ui.S(y), Ui.S(w), Ui.S(tall) + 1);
            return y + tall;
        }

        void LayoutAll()
        {
            windowHigh = WindowHeight;
            SuspendLayout();
            Font = Ui.F(16.5f);
            BackColor = Ui.Back;
            ForeColor = Ui.Text;
            ClientSize = new Size(Ui.S(WindowWidth), Ui.S(windowHigh));
            rail.BackColor = Ui.Rail;
            installPage.BackColor = optionsPage.BackColor = donePanel.BackColor = Ui.Back;
            hero.BackColor = doneHero.BackColor = Ui.Hero; // (what the round ends of the buttons on them show)
            imageBox.BackColor = driveBox.BackColor = optionsBox.BackColor = Ui.Surface;

            title.Font = optionsTitle.Font = Ui.F(27f, "semi");
            title.ForeColor = optionsTitle.ForeColor = Ui.Text;
            imageName.Font = Ui.F(17f, "medium");
            imageName.ForeColor = Ui.Text;
            imageName.Cut = true;
            imageLabel.Font = Ui.F(15f);
            imageButton.Font = download.Font = Ui.F(16f, "medium");
            imageButton.Outline = refresh.Outline = back.Outline = true;
            where.Font = Ui.F(19f, "medium");
            where.ForeColor = Ui.Text;
            places.BackColor = Ui.Surface;
            usb.Font = inside.Font = Ui.F(16.5f, "medium");
            list.BackColor = Ui.Surface;
            list.ItemHeight = Ui.S(DriveList.Row);
            empty.Font = Ui.F(16.5f);
            empty.ForeColor = Ui.Soft;
            beside.Font = whole.Font = Ui.F(16f, "medium");
            volumeLabel.Font = sizeLabel.Font = Ui.F(15f);
            volumeLabel.ForeColor = sizeLabel.ForeColor = Ui.Faint;
            sizeUnit.ForeColor = Ui.Soft;
            volumeBox.Font = sizeBox.Font = Ui.Plain(16f);
            volumeBox.BackColor = sizeBox.BackColor = Ui.Field;
            volumeBox.ForeColor = sizeBox.ForeColor = Ui.Text;
            foreach (LinkLabel link in new[] { missing, details, remove })
            {
                link.Font = Ui.F(15f);
                Ui.Link(link);
            }
            secureBox.Font = diagnostics.Font = Ui.F(17f, "medium");

            go.Font = update.Font = Ui.F(18f, "medium");
            Hero.Dress(go, update, close);
            close.Font = Ui.F(17f, "medium");
            close.Outline = true;
            doneRestart.Font = Ui.F(16.5f, "medium");
            doneRestart.BackColor = Ui.Primary;
            doneRestart.ForeColor = Ui.PrimaryText;
            if (done) BuildDone();
            else if (tool != null) ArrangeTool();
            else Flow();
            ResumeLayout(true);
            rail.Invalidate();
        }

        // The bar at the left: the mark, over the places
        void PaintRail(object sender, PaintEventArgs e)
        {
            if (Ui.Contrast)
            {
                using (var pen = new Pen(Ui.Hair)) e.Graphics.DrawLine(pen, rail.Width - 1, 0, rail.Width - 1, rail.Height);
                return;
            }
            Art.Mark(e.Graphics, rail.Width / 2f, Ui.Sf(45), Ui.Sf(24));
        }

        void PaintImage(object sender, PaintEventArgs e)
        {
            Art.Icon(e.Graphics, origin != null && origin.Result == Origin.Verified ? "shield" : "note", Ui.Sf(18), (imageBox.Height - Ui.Sf(22)) / 2, Ui.Sf(22), Ui.Text);
        }

        // Where the words of the black panel end, over its buttons
        int HeroFoot { get { return 20 + 58 + 18 + (updates ? 48 + 10 : 0); } }

        // Links one after another in a row, and in more rows where they do not fit; the foot of the last (unscaled). put: they go there (else
        // it is only worked out)
        static int Links(bool put, int x, int y, int width, params LinkLabel[] links)
        {
            int at = Ui.S(x), top = y;
            foreach (LinkLabel link in links)
            {
                int w = Math.Min(Ui.S(width), Ui.LabelWidth(link) + Ui.S(6));
                if (at > Ui.S(x) && at + w > Ui.S(x + width)) { at = Ui.S(x); top += 24; }
                if (put) link.SetBounds(at, Ui.S(top), w, Ui.S(24));
                at += w + Ui.S(18);
            }
            return top + 24;
        }

        // Where everything goes, and how tall the window is. What a translation makes taller than the English pushes down what is under it
        // (every text is read whole, in every language); the list gives up the room that it does not need, and past that the window grows, and
        // stays that tall (windowHigh). It runs each time that something changes, so each thing goes straight to its place: what stays where
        // it was is not moved, nor drawn, again.
        void Flow()
        {
            if (done || !made) return;
            var disk = list.SelectedItem as DiskInfo;
            bool internalPlace = Where == Place.Internal, has = disk != null && disk.HasHades;
            bool volumes = internalPlace && beside.Checked && disk != null && !has;

            int y = T(title, 0, 0, Main, 34) + 10;

            // the image: its name and what is known of it, and at the right the two ways to have another. In a language whose buttons are
            // wide they give part of their sides to the name, which says the version.
            int words = 0, another = 0, get = 0;
            for (int less = 0; less <= 16; less += 16)
            {
                another = Math.Max(Ui.S(110), Ui.ButtonWidth(imageButton) - Ui.S(less));
                get = Math.Max(Ui.S(110), Ui.ButtonWidth(download) - Ui.S(less));
                words = (int)((Ui.S(Main - 14) - another - get - 2 * Ui.S(10)) / Ui.Scale) - 54;
                if (Ui.OneLine(null, imageName.Text, imageName.Font, Installer.Say.Line) <= Ui.S(words)) break;
            }
            R(imageName, 54, 13, words, 26);
            int tall = Math.Max(72, T(imageLabel, 54, 38, words, 20) + 14);
            imageButton.SetBounds(Ui.S(Main - 14) - another, (Ui.S(tall) - Ui.S(44)) / 2, another, Ui.S(44));
            download.SetBounds(imageButton.Left - Ui.S(10) - get, imageButton.Top, get, Ui.S(44));
            R(imageBox, 0, y, Main, tall);
            imageBox.Invalidate();
            y += tall + 12;

            // the drives: the question with the two places next to it, or under it
            int top = 12;
            places.Height = Ui.S(48);
            int across = places.Arrange();
            bool beneath = Ui.LabelWidth(where) + Ui.S(12) + across > Ui.S(Main - 32);
            T(where, 18, beneath ? top + 2 : top + 11, beneath ? Main - 36 : Main - 36 - (int)Math.Ceiling(across / Ui.Scale), 26);
            if (beneath) top = (int)(where.Bottom / Ui.Scale) + 8;
            places.SetBounds(beneath ? Ui.S(14) : Ui.S(Main - 14) - across, Ui.S(top), across, Ui.S(48));
            top += 48 + 12;

            // (what is under the list, from its foot)
            int under = 0, way = 0, label = 0;
            if (internalPlace)
            {
                beside.Width = whole.Width = Ui.S(286);
                way = Math.Max(beside.Needed(58), whole.Needed(58));
                under += way + 10;
            }
            if (volumes)
            {
                volumeLabel.Width = Ui.S(330);
                sizeLabel.Width = Ui.S(220);
                label = Math.Max(Ui.Grown(volumeLabel, 20, 200), Ui.Grown(sizeLabel, 20, 200));
                under += label + 4 + 32 + 10;
            }
            // (that of each: Visible says no too while the page is not on show)
            hint.Visible = !Uefi;
            hint.Font = Ui.F(15f);
            hint.ForeColor = Ui.Soft;
            int hinted = Uefi ? 0 : Tall(hint, Main - 36, 20);
            if (hinted > 0) under += hinted + 6;
            LinkLabel[] links = internalPlace ? new[] { missing, details, remove } : has ? new[] { missing, remove } : new[] { missing };
            int rows = Links(false, 18, 0, Main - 36 - 60, links);
            int foot = Math.Max(40, rows + 4) + 12;
            int least = DriveList.Row * 2 - 8;
            const int options = 66;
            int room = windowHigh - 2 * Edge - y - options - 12;
            if (top + least + 8 + under + foot > room)
            {
                windowHigh += top + least + 8 + under + foot - room;
                room = top + least + 8 + under + foot;
            }
            R(driveBox, 0, y, Main, room);
            int listFoot = room - foot - under - 8;
            // (whole rows: a card cut in half says that there are more)
            int high = listFoot - top, shown = Math.Min(list.Items.Count, (high + 8) / DriveList.Row);
            if (list.Items.Count > shown || shown == 0) R(list, 14, top, Main - 28, high);
            else R(list, 14, top, Main - 28, shown * DriveList.Row);
            R(empty, 18, top + 4, Main - 36, high - 4);
            list.Visible = list.Items.Count > 0;
            empty.Visible = !list.Visible;
            int at = listFoot + 8;
            if (internalPlace)
            {
                R(beside, 14, at, 286, way);
                R(whole, 310, at, 286, way);
                at += way + 10;
            }
            if (volumes)
            {
                R(volumeLabel, 18, at, 330, label);
                R(sizeLabel, 372, at, 220, label);
                at += label + 4;
                R(volumeBox, 18, at, 330, 32);
                R(sizeBox, 372, at, 96, 32);
                R(sizeUnit, 476, at + 4, 80, 24);
            }
            if (hinted > 0) R(hint, 18, at, Main - 36, hinted + 1);
            Links(true, 18, room - foot + 8, Main - 36 - 60, links);
            R(refresh, Main - 14 - 40, room - 12 - 40, 40, 40);
            y += room + 12;
            R(moreOptions, 0, y, Main, options);

            // the options
            R(back, 0, 0, 44, 44);
            int head = Math.Max(44, T(optionsTitle, 58, 4, Main - 58, 36)) + 14;
            secureBox.Width = diagnostics.Width = Ui.S(Main - 24);
            int one = secureBox.Needed(64), two = diagnostics.Needed(64);
            R(secureBox, 12, 14, Main - 24, one);
            R(diagnostics, 12, 14 + one + 8, Main - 24, two);
            ready.Width = Ui.S(Main);
            int first = ready.Needed(76);
            R(ready, 0, head, Main, first);
            films.Width = Ui.S(Main);
            int second = films.Needed(76);
            R(films, 0, head + first + 12, Main, second);
            first += 12 + second;
            R(optionsBox, 0, head + first + 12, Main, 14 + one + 8 + two + 14);

            // the black panel, as tall as the page; what it says must fit between the eclipse and its buttons
            hero.Width = Ui.S(Side);
            int says = (int)Math.Ceiling(hero.WordsHeight(null) / Ui.Scale) + HeroFoot + 24;
            if (says > windowHigh - 2 * Edge) windowHigh = says + 2 * Edge;
            Stand();
        }

        // The window at its height (windowHigh), with what goes with it. A window that grew past the foot of its display goes up, and one that
        // is taller than the display is drawn smaller.
        void Stand()
        {
            if (!Ui.FixedScale && IsHandleCreated && Visible && WindowState == FormWindowState.Normal)
            {
                Rectangle area = Screen.FromControl(this).WorkingArea;
                float most = Math.Max(0.8f, (area.Height - (Height - ClientSize.Height)) / (float)windowHigh);
                if (Ui.Scale > most + 0.005f)
                {
                    Ui.Scale = most;
                    LayoutAll(); // (it comes back here with room enough)
                    return;
                }
            }
            var size = new Size(Ui.S(WindowWidth), Ui.S(windowHigh));
            if (ClientSize != size) ClientSize = size;
            int high = windowHigh - 2 * Edge;
            rail.SetBounds(0, 0, Ui.S(RailWidth), Ui.S(windowHigh));
            int y = 86;
            foreach (RailButton b in new[] { railInstall, railTools })
            {
                b.Width = Ui.S(100);
                R(b, 12, y, 100, b.Needed(68));
                y += (int)(b.Height / Ui.Scale) + 6;
            }
            railLanguage.Width = railRestart.Width = Ui.S(100);
            int below = railLanguage.Needed(68), above = railRestart.Needed(68);
            R(railLanguage, 12, windowHigh - 14 - below, 100, below);
            R(railRestart, 12, windowHigh - 14 - below - 4 - above, 100, above);
            R(installPage, Left0, Edge, Main, high);
            R(optionsPage, Left0, Edge, Main, high);
            R(hero, Left0 + Main + Between, Edge, Side, high);
            int foot = high - 20 - 58;
            R(update, 20, foot, Side - 40, 58);
            if (updates) R(go, 20, foot - 10 - 48, Side - 40, 48);
            else R(go, 20, foot, Side - 40, 58);
            R(stages, Left0, Edge, Whole, high);
            R(stopOver, (Whole - 320) / 2, high - 20 - 48, 320, 48);
            R(donePanel, Left0, Edge, Whole, high);
            if (!Ui.FixedScale && IsHandleCreated && Visible)
            {
                Rectangle area = Screen.FromControl(this).WorkingArea;
                if (Bottom > area.Bottom) Top = Math.Max(area.Top, area.Bottom - Height);
            }
        }
    }
}
