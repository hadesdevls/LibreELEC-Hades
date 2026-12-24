// LibreELEC Hades installer for Windows: the window (MainForm), the panel at the end.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Text;
using System.Windows.Forms;

namespace Hades.Installer
{
    // The page at the end: what to do now
    sealed partial class MainForm
    {
        // What the last page says: at the left, on black, that it is done; at the right, how to start it. It is made again when the language or
        // the scale changes.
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
                if (c == doneHero) continue;
                donePanel.Controls.RemoveAt(i);
                if (doneRestart.Parent != null) doneRestart.Parent.Controls.Remove(doneRestart);
                c.Dispose();
            }

            // at the left
            var said = new List<HeroLine>();
            said.Add(new HeroLine("ok", updated ? L.F("On {0}, with your settings as they were. Checked by reading back what was written.", name)
                                                : L.T("All that was written was read back, and it is the same")));
            if (doneMoved != null)
            {
                said.Add(new HeroLine("move", L.T("With your settings, your add-ons and their accounts, and your library")));
                said.Add(new HeroLine("note", L.T("The drive that you moved from is as it was, with your accounts on it: before you give it to somebody, remove Hades " +
                                                  "from it in Tools and choose there to overwrite everything it held")));
                if (doneMoved.Known == false)
                    said.Add(new HeroLine("shield", L.T("With Secure Boot, the first start may ask whether this drive is yours: press Enter")));
            }
            if (doneFilms && doneMoved == null && !updated)
                said.Add(new HeroLine("film", L.T("Your space for films is the drive “Films”: copy to it what you want to see in Hades")));
            // (what became of the folder of the diagnostics, and of the choices of the old boot menus: BootMenus)
            if (updated && doneDiag != null && doneDiag.Boot != null && doneDiag.Boot.Text().Length > 0) said.Add(new HeroLine("note", doneDiag.Boot.Text()));
            if (updated && doneDiag != null && doneDiag.Chosen != null && doneDiag.Chosen.Text().Length > 0) said.Add(new HeroLine("note", doneDiag.Chosen.Text()));
            if (updated && doneDiag != null && doneDiag.Text().Length > 0) said.Add(new HeroLine("file", doneDiag.Text()));
            if (donePace != null && donePace.Said(disk.Stick, false).Length > 0) said.Add(new HeroLine("speed", donePace.Said(disk.Stick, false)));
            const int left = 380;
            R(doneHero, 0, 0, left, windowHigh - 2 * Edge);
            doneHero.Tell(updated ? L.T("LibreELEC Hades is updated") : L.F("Hades is ready on your {0}", name), said, 20 + 48 + 18);

            // at the right: the steps
            const int x = 18, W = Whole - left - Between, inner = W - 2 * x;
            var steps = new Box();
            steps.BackColor = Ui.Surface;
            var head = new Say();
            head.Text = L.T("Now, try it");
            head.Font = Ui.F(19f, "medium");
            head.ForeColor = Ui.Text;
            steps.Controls.Add(head);
            int y = T(head, x, 16, inner, 26) + 16, n = 0;
            Func<string, string, bool, StepRow> step = delegate(string title, string body, bool last)
            {
                var row = new StepRow();
                row.Number = ++n;
                row.Title = title;
                row.Body = body;
                row.Last = last;
                row.AccessibleName = title + ". " + body;
                R(row, x, y, inner, 10);
                steps.Controls.Add(row);
                return row;
            };
            Action<StepRow, int> ends = delegate(StepRow row, int also) // also: what else it holds under its words (pixels)
            {
                row.Height = Math.Max(Ui.S(38), row.Tall + also) + (row.Last ? 0 : Ui.S(16));
                y = (int)Math.Ceiling((row.Top + row.Height) / Ui.Scale) + 16;
            };

            // Secure Boot: the code of the blue screen of the first start, and what to do there
            bool secure = doneSecure != null && doneSecure.Enabled;
            StepRow one = step(place == Place.Usb ? L.T("Restart the PC with the drive plugged in") : L.T("Restart the PC"), "", false);
            int w = Math.Min(Ui.ButtonWidth(doneRestart), one.Width - Ui.S(52));
            doneRestart.SetBounds(Ui.S(52), one.Tall + Ui.S(10), w, Ui.S(44));
            one.Controls.Add(doneRestart);
            ends(one, Ui.S(10 + 44));
            if (secure)
            {
                bool coded = doneSecure.Code != null, kept = doneSecure.KeyKept;
                string how = kept
                    ? L.T("This Hades keeps its key: GRUB and the kernel were signed again with it, and the PC already accepts it.")
                    : coded
                    ? L.T("The first time Hades starts, a blue screen appears. Choose “Enroll MOK”, “Continue”, “Yes”, type this code and choose " +
                          "“Reboot”. It is asked only once. Keep the code until then.")
                    : L.T("This PC did not take the request that makes the blue screen offer the key by itself. On the first start choose " +
                          "“Enroll key from disk”, the disk of Hades, the file HADES-SB.CER, then “Continue”, “Yes” and “Reboot”. No code is asked for.");
                // the secret of the drive could not be written, and this PC lists other drives: the first start asks (DriveSecret.Result)
                if (doneSecure.Drive != null && doneSecure.Drive.WillAsk)
                    how = L.Sentences(how, L.T("The first time Hades starts with Secure Boot, it may ask whether this drive is yours. If it is, press Enter " +
                                               "(or the power button once)."));
                StepRow key = step(kept ? L.T("Secure Boot: nothing to accept again")
                                        : coded ? L.T("Secure Boot: one step the first time")
                                                : L.T("Secure Boot: accept the key on the first start"), how, false);
                if (coded)
                {
                    var code = new Callout();
                    code.Text = string.Join(" ", System.Linq.Enumerable.Select(doneSecure.Code.ToCharArray(), c => c.ToString()));
                    code.Font = Ui.F(32f, "semi");
                    code.ForeColor = Ui.Text;
                    code.BackColor = Ui.Surface2;
                    code.TextAlign = ContentAlignment.MiddleCenter;
                    code.SetBounds(Ui.S(52), key.Tall + Ui.S(10), Ui.S(180), Ui.S(56));
                    code.Padding = new Padding(0, (Ui.S(56) - TextRenderer.MeasureText("0", code.Font).Height) / 2, 0, 0);
                    key.Controls.Add(code);
                }
                ends(key, coded ? Ui.S(10 + 56) : 0);
            }
            string pressed = BootKey();
            string choose = place == Place.Usb ? L.T("Then choose the entry of the drive that says UEFI.")
                                               : L.F("Then choose {0}, not “Windows Boot Manager”.", name);
            ends(step(L.T("Does Windows start again?"),
                      L.Sentences(pressed != null
                          ? L.F("Restart, and as soon as the PC turns on press {0} several times: it is the usual key of this make of PC.", pressed)
                          : L.T("Restart, and as soon as the PC turns on press the key of its boot menu several times (F8, F9, F11, F12 or Esc, by the maker)."),
                                  choose), updated), 0);
            if (doneMoved != null)
                ends(step(L.T("It is your Hades, on another disk"),
                          doneMoved.Grows ? L.T("It starts as it was. In its first start it takes the rest of the disk for itself, while you use it.")
                                          : L.T("It starts as it was, with everything in its place."), true), 0);
            else if (!updated)
                // (an image with hades-bootnext restarts into itself on UEFI; an older one, or a start by BIOS, goes by the boot order)
                ends(step(L.T("Hades guides you from there"),
                          L.Sentences(L.T("The first time, Hades prepares its space and restarts by itself; if Windows starts, choose Hades again."),
                                      doneSetup ? L.T("Then it puts in place what you left ready and asks only the rest.") : "",
                                      L.T("If the TV shows nothing, your phone can say why: “Tools” in this program has a code for it.")), true), 0);

            // and the rest, for whoever wants it
            var more = new RowButton();
            more.Text = L.T("Good to know");
            more.Detail = L.T("The entries of the Hades menu, and how to go back to Windows");
            more.Click += delegate { Note.Show(this, more.Text, GoodToKnow(place)); };
            donePanel.Controls.Add(steps);
            donePanel.Controls.Add(more);
            // (the window grows where a translation makes all of this taller: Stand)
            int need = Math.Max(y + 4 + Between + 66, (int)Math.Ceiling(doneHero.WordsHeight(null) / Ui.Scale) + doneHero.Foot + 24);
            windowHigh = Math.Max(windowHigh, need + 2 * Edge);
            int high = windowHigh - 2 * Edge;
            R(steps, left + Between, 0, W, high - Between - 66);
            R(more, left + Between, high - 66, W, 66);
            R(doneHero, 0, 0, left, high);
            // (a smaller eclipse where the words need its place)
            float above = high - doneHero.Foot - doneHero.WordsHeight(null) / Ui.Scale - 16;
            doneHero.DiscRadius = Math.Max(56, Math.Min(102, (above - 34) / 2));
            doneHero.DiscY = doneHero.DiscRadius < 102 ? 34 + doneHero.DiscRadius : 190 - Math.Max(0, 292 - above);
            R(close, 20, high - 20 - 48, left - 40, 48);
            Stand();
        }

        // The key of the boot menu of this PC (FirmwareBoot.MenuKey), or null
        string bootKey;
        bool bootKeyAsked;

        string BootKey()
        {
            if (!bootKeyAsked)
            {
                bootKeyAsked = true;
                string maker = "";
                bool laptop = false;
                if (Test != null) maker = "ASUSTeK COMPUTER INC."; // (the captures do not depend on the PC that makes them)
                else FirmwareBoot.Maker(out maker, out laptop);
                bootKey = FirmwareBoot.MenuKey(maker, laptop);
            }
            return bootKey;
        }

        // What the entries of the menu of Hades do (the words of the menu itself), and what is worth knowing on the way back to Windows
        string GoodToKnow(Place place)
        {
            var sb = new StringBuilder();
            sb.AppendLine(L.T("What each entry of the Hades menu does")).AppendLine();
            bool hides = plan != null && plan.HidesOtherDisks;
            Action<string, string> entry = delegate(string what, string does) { sb.Append("•  ").Append(what).Append("  ").AppendLine(does); };
            string normal = hides ? L.T("The normal start. The other NVMe and SATA disks stay hidden.") : L.T("The normal start.");
            string gone = L.T("Settings and add-ons stay in memory only, gone at power off.");
            if (plan != null && plan.SaysVersion)
            {
                entry("Start LibreELEC Hades", normal);
                entry("Start and see the disks of the PC", L.T("The same, and shows the internal disks, mounted read-only."));
                entry("Try without saving anything", gone);
                entry("Install on a disk", L.T("Installs Hades on a disk you choose, erasing it, or beside another Linux. Asks twice first."));
                sb.AppendLine().AppendLine(L.T("The menu is in English until you choose another language in Hades."));
            }
            else
            {
                entry(L.T("Run (recommended)"), normal);
                if (hides) entry(L.T("Run (internal disks read-only)"), L.T("Like Run, and shows the internal disks, mounted read-only."));
                entry("Live", gone);
                entry("Installer", L.T("Installs Hades on a disk you choose, erasing it. Asks twice first."));
            }
            sb.AppendLine();
            sb.AppendLine(L.T("To go back to Windows, shut Hades down and turn the PC on without pressing anything."));
            if (Pc.SecureBoot == 1 && !(doneSecure != null && doneSecure.Enabled))
                sb.AppendLine().AppendLine(L.T("Secure Boot is turned on in this PC: Hades will not start until it is turned off in the BIOS. Turn it back on whenever you want to play something that requires it."));
            sb.AppendLine();
            if (place == Place.Usb)
                sb.Append(L.T("If Windows says that a drive has to be formatted, press Cancel: it is the part of Hades, which Windows cannot read."));
            else
            {
                sb.AppendLine(L.T("To remove it: open this program, choose \"internal disk\", the disk, and \"Remove LibreELEC Hades\".")).AppendLine();
                sb.Append(L.T("If you ever reinstall Windows, unplug this disk first, or Windows may put its own startup files on it."));
            }
            return sb.ToString();
        }

        // diag: what became of the folder hades-diag in an update; pace: how fast the drive was
        // moved: it was moved there from another disk
        public void ShowDone(DiskInfo disk, Place place, bool updated, DiagKeep diag = null, SbJob secure = null, Pace pace = null, Mover.Result moved = null)
        {
            doneMoved = moved;
            donePace = pace;
            doneSecure = secure;
            doneDisk = disk;
            donePlace = place;
            doneUpdated = updated;
            doneDiag = diag;
            done = true;
            BuildDone();
            ShowPage();
            // (UpdateState is not called: what it would set is behind this page, and is set when it goes)
            doneSkippedState = true;
            railInstall.Enabled = railTools.Enabled = railRestart.Enabled = railLanguage.Enabled = true;
            doneRestart.Focus();
        }

        // The last page goes ("Install" in the bar at the left): what was skipped while it was on show is done now (the list of
        // disks again where a device came or went, else the state of what is chosen).
        public void HideDone()
        {
            if (!done) return;
            done = false;
            bool devices = doneSkippedDevices || doneUpdated || doneDisk != null; // (the disk that was written has Hades now)
            doneSkippedDevices = doneSkippedState = false;
            windowHigh = WindowHeight;
            page = Page.Install;
            if (devices) LoadDisks();
            else UpdateState();
        }

        // whether something waits for that page to go (HideDone does it)
        public bool DoneWaits { get { return doneSkippedDevices || doneSkippedState; } }
    }
}
