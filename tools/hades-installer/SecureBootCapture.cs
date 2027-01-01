// LibreELEC Hades installer for Windows: the window of Secure Boot drawn with made-up disks (--capture), with checks of what it does.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.IO;
using System.Windows.Forms;

namespace Hades.Installer
{
    static partial class SelfTest
    {
        // The box of Secure Boot and what goes with it: an image that cannot (the box says so), one that can, the explanation that opens when
        // it is ticked (with every paragraph, and with the plain one), a Hades that has its certificate (the box starts ticked), the questions
        // before writing, and the last panel in its forms. "stick": a drive without Hades; "has": one with it.
        static void CaptureSecure(string directory, DiskInfo stick, DiskInfo has)
        {
            var data = new MainForm.TestData();
            data.Spare = 700L << 30;
            data.Disks.Add(has);
            data.Disks.Add(stick);
            data.Secure.Add(has);
            data.Look.SecureBoot = 1; data.Look.ThirdPartyCa = 0; data.Look.BitLocker = 1;
            MainForm.Test = data;
            string without = Path.Combine(directory, "sb-without.img");
            long[] unused;
            byte[] made = MakeImage(4, true, out unused, 4, true, 1);
            File.WriteAllBytes(without, made);
            File.WriteAllText(without + ".sha256", Sha(made, 0, made.Length) + "  sb-without.img\n");
            bool offWithout, texted;
            using (var form = new MainForm(without))
            {
                form.Show();
                Pump(delegate { return !form.Scanning; }, 180);
                form.SelectDisk(stick);
                Pump(delegate { return true; }, 1);
                offWithout = !form.SecureKnown && !form.SecureTicked && !form.SecureCanBeSet;
                texted = form.SecureText == L.T("This image cannot: a more recent one is needed.");
                Save(form, Path.Combine(directory, "20-secure-image-cannot.png"));
            }
            ImageFile.Release(); // the window held the image it was given (ImageFile)
            File.Delete(without);
            File.Delete(without + ".sha256");
            string path = captureSecureImage.Path;
            bool offered, ticksWithYes, staysWithNo, followsDisk, keepsUnticked, wording = true, askedOnce;
            bool noticeOff, noticeOn;
            int asked = 0;
            using (var form = new MainForm(path))
            {
                form.Show();
                Pump(delegate { return !form.Scanning; }, 180);
                form.SelectDisk(stick);
                Pump(delegate { return true; }, 1);
                // offered, and off to begin with (a drive that has no Hades); the notice says what Secure Boot has to be
                offered = form.SecureKnown && form.SecureCanBeSet && !form.SecureTicked;
                noticeOff = form.NoticeText.Contains(L.T("Secure Boot is turned on in this PC: Hades can start with it, and you choose that before anything is written"));
                Save(form, Path.Combine(directory, "21-secure-off.png"));
                // the disk that has Hades with its certificate: the box starts ticked there (nothing was set yet), and off again on the other
                form.SelectDisk(has);
                Pump(delegate { return true; }, 1);
                followsDisk = form.SecureTicked;
                // (what the question of the update says of its key: as every Hades has it, and where the TPM of the PC keeps it)
                bool clear = form.SecureNote(true).Contains(L.T("Secure Boot: GRUB and the kernel are signed again with the key that this Hades already keeps. There is nothing to accept again on the blue screen."));
                Save(form, Path.Combine(directory, "23-secure-update.png"));
                form.SelectDisk(stick);
                Pump(delegate { return true; }, 1);
                followsDisk &= !form.SecureTicked;
                // a No in the explanation leaves it as it was
                MainForm.SecureAnswer = delegate { ++asked; return false; };
                form.ClickSecure();
                staysWithNo = !form.SecureTicked && asked == 1;
                // a Yes ticks it, and the image is read through for it (the button waits for that)
                MainForm.SecureAnswer = delegate { ++asked; return true; };
                form.ClickSecure();
                Pump(delegate { return !form.Scanning; }, 180);
                Pump(delegate { return true; }, 1);
                ticksWithYes = form.SecureTicked && asked == 2;
                noticeOn = form.NoticeText.Contains(L.T("Hades will start with Secure Boot: the first time, a blue screen asks you to accept its key, and this " +
                    "program tells you how"));
                Save(form, Path.Combine(directory, "22-secure-on.png"));
                // unticked by the user (no question for that), it stays unticked on the disk that has Hades with its certificate
                form.ClickSecure();
                keepsUnticked = !form.SecureTicked;
                form.SelectDisk(has);
                Pump(delegate { return true; }, 1);
                keepsUnticked &= !form.SecureTicked;
                form.SelectDisk(stick);
                Pump(delegate { return true; }, 1);
                MainForm.SecureAnswer = null;
                askedOnce = asked == 2;
                // the questions before writing say what Secure Boot does: the whole sentence, in the language of the window (and the one
                // of the erase names the 4 digits of the code)
                string eraseNote = L.T("Secure Boot: the installer makes a key for this PC and, when it is done, shows you a 4-digit code to type on the blue screen of the first start.");
                using (ConfirmForm c = MainForm.AskErase(stick, eraseNote))
                {
                    c.Show();
                    Save(c, Path.Combine(directory, "24-secure-confirm-erase.png"));
                    wording &= c.Said.Contains(eraseNote) && eraseNote.Contains("4");
                }
                string updateNote = L.T("Secure Boot is turned off for this update: the boot of Hades goes back to the one without Secure Boot, and the PC needs Secure Boot turned off in the BIOS until you update with the option ticked again.");
                using (ConfirmForm c = MainForm.AskUpdate(has, "image.img.gz", false, updateNote))
                {
                    c.Show();
                    Save(c, Path.Combine(directory, "25-secure-confirm-update-off.png"));
                    wording &= c.Said.Contains(updateNote);
                }
                // the explanation itself: with every paragraph, and the plain one
                var all = new Enroll.Look();
                all.SecureBoot = 1; all.ThirdPartyCa = 0; all.BitLocker = 1;
                var plain = new Enroll.Look();
                plain.SecureBoot = 1; plain.ThirdPartyCa = 1; plain.BitLocker = 0;
                using (SecureSheet c = MainForm.AskSecureForm(all))
                {
                    c.Show();
                    Save(c, Path.Combine(directory, "26-secure-explain-all.png"));
                    wording &= c.Said.Contains("BitLocker") && c.Said.Contains("3rd Party") && c.Said.Contains("MOK") && c.ActionReady;
                }
                using (SecureSheet c = MainForm.AskSecureForm(plain))
                {
                    c.Show();
                    Save(c, Path.Combine(directory, "27-secure-explain.png"));
                    wording &= !c.Said.Contains("BitLocker") && !c.Said.Contains("3rd Party") && c.Said.Contains("4");
                }
                using (SecureSheet c = MainForm.AskSecureForm(plain, true))
                {
                    c.Show();
                    Save(c, Path.Combine(directory, "33-secure-before-install.png"));
                    wording &= c.Said.Contains(L.T("If the drive is for another PC")) && c.Said.Contains("MOK");
                }
                // the last panel: the code, the key by hand, the key that was kept, and no Secure Boot
                var withCode = new SbJob();
                withCode.Enabled = true; withCode.NewKey = true; withCode.Enrolled = true; withCode.Code = "4821";
                var byHand = new SbJob();
                byHand.Enabled = true; byHand.NewKey = true; byHand.Manual = true;
                var kept = new SbJob();
                kept.Enabled = true; kept.KeyKept = true;
                form.ShowDone(stick, Place.Usb, false, null, withCode);
                Save(form, Path.Combine(directory, "28-done-secure-code.png"));
                form.ShowDone(stick, Place.Internal, false, null, byHand);
                Save(form, Path.Combine(directory, "29-done-secure-by-hand.png"));
                form.ShowDone(has, Place.Usb, true, null, kept);
                Save(form, Path.Combine(directory, "30-done-secure-kept.png"));
                form.ShowDone(stick, Place.Usb, false, null, null);
                Save(form, Path.Combine(directory, "31-done-no-secure.png"));
                form.HideDone();
                // the TPM of the PC keeps the key: the update says it, and asks before it makes a new one
                has.KeyInTpm = true;
                form.SelectDisk(stick);
                form.SelectDisk(has);
                Pump(delegate { return true; }, 1);
                MainForm.SecureAnswer = delegate { return true; };
                if (!form.SecureTicked) form.ClickSecure();
                MainForm.SecureAnswer = null;
                string inTpm = form.SecureNote(true);
                wording &= clear && inTpm.Contains("TPM") && inTpm == L.T("Secure Boot: the TPM of this PC keeps the key of this Hades, and gives it only to Hades as it starts. From here, the update can only make a new key, to accept once on the blue screen. To keep the key, update from inside Hades.");
                using (ConfirmForm c = MainForm.AskUpdate(has, "image.img.gz", false, inTpm))
                {
                    c.Show();
                    Save(c, Path.Combine(directory, "32-secure-confirm-update-tpm.png"));
                    wording &= c.Said.Contains(inTpm);
                }
                has.KeyInTpm = false;
                string wrong = SecureStarts(path, stick, has);
                wording &= wrong.Length == 0;
                bool ok = offWithout && texted && offered && noticeOff && noticeOn && staysWithNo && ticksWithYes && followsDisk && keepsUnticked && askedOnce && wording;
                if (!ok) ++captureFailures;
                File.WriteAllText(Path.Combine(directory, "20-secure-state.txt"),
                                  (ok ? "ok:   " : "FAIL: ") + "the box of Secure Boot. An image that cannot: off, disabled, and says so: " + (offWithout && texted) +
                                  "; one that can: offered and off for a drive without Hades: " + offered + "; the notice of this PC says what Secure Boot has to be: " +
                                  (noticeOff && noticeOn) + "; a No leaves it unticked: " + staysWithNo + "; a Yes ticks it and the image is read through: " + ticksWithYes +
                                  "; the Hades that has its certificate starts ticked: " + followsDisk + "; unticked by the user it stays so: " + keepsUnticked +
                                  "; the explanation is asked once for each tick: " + askedOnce + "; the texts say what they have to: " + wording + (wrong.Length > 0 ? "; starting with nothing said of it: NOT" + wrong : "") + "\r\n");
            }
        }

        // A PC that has Secure Boot on, and a person who said nothing of it: before Hades goes on a drive it is asked, once, and what is answered is
        // done; and without an image yet, the box can be ticked and waits for the one that comes. What was not as it has to be: "".
        static string SecureStarts(string path, DiskInfo stick, DiskInfo has)
        {
            string wrong = "", erased = "";
            int asked = 0;
            var answer = DialogResult.Cancel;
            var orders = new List<string>();
            Action<string> before = Operations.Asked;
            Operations.Asked = delegate(string what) { orders.Add(what); };
            MainForm.SecureChoice = delegate { ++asked; return answer; };
            var person = new Timer { Interval = 40 };
            person.Tick += delegate { foreach (Form f in Forms()) { var q = f as ConfirmForm; if (q != null && q.Visible) { erased += q.Said; q.AnswerYes(); } } };
            person.Start();
            Action<string, bool> must = delegate(string what, bool so) { if (!so) wrong += " " + what + ";"; };
            try
            {
                foreach (DialogResult one in new[] { DialogResult.Cancel, DialogResult.No, DialogResult.OK })
                {
                    ImageFile.Release();
                    using (var form = new MainForm(path))
                    {
                        answer = one;
                        asked = 0;
                        erased = "";
                        orders.Clear();
                        form.Show();
                        Pump(delegate { return !form.Scanning; }, 180);
                        form.SelectDisk(stick);
                        Pump(delegate { return form.GoReady; }, 30);
                        form.PressGo();
                        Pump(delegate { return orders.Count > 0; }, one == DialogResult.Cancel ? 2 : 60);
                        Pump(delegate { return true; }, 1);
                        string note = L.T("Secure Boot: the installer makes a key for this PC and, when it is done, shows you a 4-digit code to type on the blue screen of the first start.");
                        must(one + ": it is asked once (" + asked + ")", asked == 1);
                        if (one == DialogResult.Cancel) must("to stop writes nothing", orders.Count == 0 && erased.Length == 0 && !form.SecureTicked);
                        else must(one + ": it goes on by itself, with what was answered (" + string.Join("; ", orders.ToArray()) + ")", orders.Count == 1 && form.SecureTicked == (one == DialogResult.OK) &&
                                  erased.Contains(note) == (one == DialogResult.OK));
                        if (one != DialogResult.No) continue;
                        must("without it, the question of the erase says what the BIOS needs", erased.Contains(MainForm.SecureOffForTest));
                        form.HideDone();
                        Pump(delegate { return form.GoReady; }, 30);
                        form.PressGo();
                        Pump(delegate { return orders.Count > 1; }, 30);
                        must("the next drive is not asked about again", asked == 1 && orders.Count == 2);
                    }
                }
                ImageFile.Release();
                using (var form = new MainForm(null))
                {
                    form.Show();
                    Pump(delegate { return !form.Scanning; }, 60);
                    form.SelectDisk(stick);
                    Pump(delegate { return true; }, 1);
                    bool could = form.SecureCanBeSet && form.SecureText == L.T("Only if this PC keeps Secure Boot turned on.");
                    MainForm.SecureAnswer = delegate { return true; };
                    form.ClickSecure();
                    MainForm.SecureAnswer = null;
                    must("with no image yet it can be ticked", could && form.SecureTicked);
                    form.ChooseImageForTest(path);
                    Pump(delegate { return !form.Scanning && form.ImageRead; }, 180);
                    must("... and it stays so for the image that comes", form.SecureTicked);
                }
            }
            finally
            {
                person.Stop();
                person.Dispose();
                Operations.Asked = before;
                MainForm.SecureChoice = null;
                ImageFile.Release();
            }
            return wrong;
        }
    }
}
