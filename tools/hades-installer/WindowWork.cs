// LibreELEC Hades installer for Windows: the window (MainForm), the work on a disk: installing, updating and removing, and
// what is asked on the way.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.IO;
using System.Text;
using System.Windows.Forms;

namespace Hades.Installer
{
    // The work on a disk
    sealed partial class MainForm
    {
        // The question of the restart (FirmwareBoot), from the bar at the left or from the last page. Its box for the shortcut starts as it was
        // left the time before.
        void AskRestart()
        {
            if (busy) return;
            shortcutWanted = FirmwareBoot.Ask(this, false, shortcutWanted);
        }

        // failed: asked when the work ends with an error; true when it has dealt with it (nothing more is
        // said then). null: every error is shown.
        void Run(DoWorkEventHandler work, Action<object> done, Func<Exception, bool> failed = null)
        {
            busy = true;
            stages.Permille = 0;
            stages.Line = status = "";
            stopOver.Text = L.T("Stop overwriting");
            stopOver.Visible = false;
            SetStages(removing);
            UpdateState();
            clock.Restart();
            var worker = new BackgroundWorker();
            worker.WorkerReportsProgress = true;
            worker.ProgressChanged += delegate(object s, ProgressChangedEventArgs e)
            {
                stages.Permille = Math.Max(0, Math.Min(1000, e.ProgressPercentage));
                Say((string)e.UserState);
                bool can = overwriting != null && overwriting.CanStop;
                if (stopOver.Visible != can) stopOver.Visible = can;
            };
            // (what can take hours is not left half way by a PC that goes to sleep by itself)
            worker.DoWork += delegate(object s, DoWorkEventArgs e)
            {
                using (new Awake()) work(s, e);
            };
            worker.RunWorkerCompleted += delegate(object s, RunWorkerCompletedEventArgs e)
            {
                busy = false;
                removing = moving = false;
                overwriting = null;
                stopOver.Visible = false;
                if (e.Error != null)
                {
                    Log.Line("failed: " + e.Error);
                    UpdateState();
                    Say(L.T("It was not completed."));
                    if (failed != null && failed(e.Error)) return;
                    Note.Show(this, L.T("It was not completed."), e.Error.Message);
                    LoadDisks();
                    return;
                }
                Log.Line("done in " + clock.Elapsed.TotalSeconds.ToString("0") + " s");
                done(e.Result);
            };
            current = worker;
            worker.RunWorkerAsync();
        }

        bool moving;             // what is done is moving Hades to another disk
        bool removing;           // what is done is removing Hades: its two stages, not those of writing an image
        Overwrite overwriting;   // ... and overwriting what it held; null: that is not done

        // The stages that are on show while a disk is worked on, and where in the progress each of them starts (the
        // operations report writing as the first part of the bar, and reading it back as the rest).
        void SetStages(bool removal)
        {
            if (removal)
            {
                stages.Stages = new[] { L.T("Deleting the Hades partitions"),
                                        L.T("Giving the space back, or leaving the disk ready for Windows") };
                stages.Short = new[] { L.T("Deleting"), L.T("Giving the space back") };
                stages.Cuts = new[] { 600 };
                if (overwriting != null)
                {
                    stages.Stages[0] = L.T("Overwriting everything it held");
                    stages.Short[0] = L.T("Overwriting");
                    stages.Cuts = new[] { Operations.OverwriteCut };
                }
            }
            else
            {
                stages.Stages = new[] { L.T("Preparing the drive"),
                                        L.T("Checking the image and writing it"),
                                        L.T("Reading it back and comparing it with the image") };
                stages.Short = new[] { L.T("Prepare"), L.T("Write"), L.T("Check") };
                stages.Cuts = new[] { 50, 600 };
                if (moving)
                {
                    stages.Stages = new[] { L.T("Preparing the drive"), L.T("Copying Hades to it"), L.T("Reading it back and comparing it") };
                    stages.Short = new[] { L.T("Prepare"), L.T("Copy"), L.T("Check") };
                }
            }
            stages.Foot = overwriting == null ? 0 : 58;
            stages.Warning = L.Sentences(L.T("Do not unplug the drive or turn the PC off."), overwriting == null ? "" :
                L.T("If you stop the overwriting, Hades is removed all the same, but what is left could still be recovered."));
        }

        BackgroundWorker current;

        void Report(int permille, string text)
        {
            if (current != null) current.ReportProgress(permille, text);
        }

        void Start()
        {
            var disk = list.SelectedItem as DiskInfo;
            if (disk == null || busy || reading > 0 || plan == null) return;
            Place place = Where;
            bool besideMode = place == Place.Internal && beside.Checked;
            var choice = volumeBox.SelectedItem as VolumeChoice;
            string image = imagePath;
            ImagePlan chosen = plan;
            bool diagnose = diagnostics.Checked && chosen.SwitchOffset >= 0;
            SbJob secureJob = NewSecureJob(chosen);
            Setup answers = NewAnswers(chosen);
            string notes = L.Paragraphs(SecureNote(false), AnswersNote(answers));
            var pace = new Pace();
            if (!OriginAccepted(secureJob != null)) return;

            if (besideMode)
            {
                if (choice == null || choice.Spare <= 0) return;
                size.Settle(); // (a number that was typed and not left)
                long storage = (long)size.Value << 30;
                using (ConfirmForm confirm = AskBeside(disk, choice.Partition.Letter, storage + chosen.System.Size, notes))
                    if (confirm.ShowDialog(this) != DialogResult.OK) return;
                Log.Line("start beside: disk " + disk.Number + " " + disk.Name + ", volume " + choice.Partition.Letter + ", storage " + storage +
                         (secureJob != null ? ", Secure Boot" : "") + (answers != null ? ", answers: " + answers.Fields() : ""));
                Run(delegate { Operations.InstallBeside(disk, choice.Partition, storage, chosen, diagnose, Report, secureJob, pace, answers); },
                    delegate { doneSetup = answers != null; ShowDone(disk, place, false, null, secureJob, pace); });
                return;
            }

            // (the button is off for such a disk, and Operations.InstallWhole looks at the disk again and refuses)
            if (disk.Kept != null) return;
            long hades = FilmsOn();
            using (ConfirmForm confirm = AskErase(disk, notes, hades > 0 ? new Films(disk.Size, hades).Size : 0))
                if (confirm.ShowDialog(this) != DialogResult.OK) return;
            Log.Line("start whole " + place + ": disk " + disk.Number + " " + disk.Name + " <- " + image + (secureJob != null ? ", Secure Boot" : "") +
                     (answers != null ? ", answers: " + answers.Fields() : "") + (hades > 0 ? ", with a space for films behind " + hades + " bytes" : ""));
            Run(delegate { Operations.InstallWhole(disk, chosen, place, diagnose, Report, secureJob, pace, answers, hades); },
                delegate { doneFilms = hades > 0; doneSetup = answers != null; ShowDone(disk, place, false, null, secureJob, pace); });
        }

        void StartUpdate()
        {
            var disk = list.SelectedItem as DiskInfo;
            if (disk == null || busy || reading > 0 || plan == null || !plan.Scanned || !disk.HasHades) return;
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

        // What the first start of this install finds answered (null: nothing was answered, or the image is older than that, and nothing changes in
        // what is written)
        Setup NewAnswers(ImagePlan chosen) { return Answers.Any && Answers.Fits && chosen != null && chosen.Answers != null ? Answers.Copy() : null; }

        // ... and what the questions before writing say of it
        static string AnswersNote(Setup answers)
        {
            return answers == null ? "" : L.F("Left ready for its first start: {0}.", L.List(answers.Said()));
        }

        // What the questions before writing say of Secure Boot ("" when the box is off and the Hades of the disk had none). (For the tests as well.)
        internal string SecureNote(bool updating)
        {
            bool on = secureBox.Checked && plan != null && plan.SecureState == 1;
            if (!on)
                return updating && diskSecure
                    ? L.T("Secure Boot is turned off for this update: the boot of Hades goes back to the one without Secure Boot, and the PC needs " +
                          "Secure Boot turned off in the BIOS until you update with the option ticked again.")
                    : "";
            if (updating && diskKeyInTpm)
                return L.T("Secure Boot: the TPM of this PC keeps the key of this Hades, and gives it only to Hades as it starts. From here, the update can " +
                           "only make a new key, to accept once on the blue screen. To keep the key, update from inside Hades.");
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
            var pace = new Pace();
            Log.Line("start update " + place + (take ? ", taking the partition" : "") + ": disk " + disk.Number + " " + disk.Name +
                     " <- " + image + (secureJob != null ? ", Secure Boot" + (newKey ? " with a new key" : "") : ""));
            Run(delegate(object s, DoWorkEventArgs e) { e.Result = Operations.Update(disk, chosen, place, diagnose, Report, take, secureJob, twin, pace); },
                delegate(object result) { doneSetup = false; ShowDone(disk, place, true, result as DiagKeep, secureJob, pace); },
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
                            Log.Line("secure boot: the key of the disk is not in its storage, or only its TPM has it: the user " + (again ? "has a new one made" : "does not"));
                            if (again) RunUpdate(disk, chosen, place, diagnose, image, take, true, twin);
                            else LoadDisks();
                            return true;
                        }
                        Note.Show(this, L.T("It was not completed."), key.Message);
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
                    Note.Show(this, secureBox.Text, SecureNote(true));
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

        // From the page that moves Hades: to the disk "to", with its question. take: the first drive is taken from the programs that have it open
        internal void MoveTo(DiskInfo from, DiskInfo to, Mover.Offer offer, bool take = false)
        {
            if (busy || from == null || to == null) return;
            if (!take)
                using (ConfirmForm confirm = AskMove(from, to, offer.Films > 0 ? offer.Films + to.Size - offer.Need : 0))
                    if (confirm.ShowDialog(this) != DialogResult.OK) return;
            Log.Line("start move: disk " + from.Number + " " + from.Name + " -> disk " + to.Number + " " + to.Name + (take ? ", taking the first" : ""));
            moving = true;
            Run(delegate(object s, DoWorkEventArgs e) { e.Result = Mover.Run(from, to, Report, take); },
                delegate(object result)
                {
                    doneSetup = false;
                    ShowDone(to, Mover.PlaceOf(to), false, null, null, null, (Mover.Result)result);
                },
                delegate(Exception error)
                {
                    if (take || !(error is PartitionInUseException)) return false;
                    bool wsl = Wsl.Running, taken;
                    using (ConfirmForm ask = AskHold(from, wsl)) taken = ask.ShowDialog(this) == DialogResult.OK;
                    Log.Line("the drive that it moves from is in use (WSL running: " + wsl + "): the user " + (taken ? "has it taken" : "leaves it as it is"));
                    if (taken) MoveTo(from, to, offer, true);
                    return true;
                });
        }

        // From the page of the tools: the drive that is chosen there
        internal void RemoveFrom(DiskInfo disk)
        {
            if (disk != null) StartRemove(disk, disk.Removable ? Place.Usb : Place.Internal);
        }

        void StartRemove(DiskInfo disk, Place place)
        {
            if (busy || reading > 0) return;
            if (disk == null || !disk.HasHades)
            {
                Note.Show(this, L.T("Remove LibreELEC Hades"), L.T(
                    "In the list, choose the internal disk that has Hades (it says so under its name: \"has LibreELEC Hades\").\r\n\r\n" +
                    "Removing it deletes the Hades partitions and gives their space back to the partition that it came from. " +
                    "If the whole disk was for Hades, it is left empty and ready for Windows."));
                return;
            }
            string image = imagePath; // (the image that is chosen is not erased either)
            // (what would be deleted, read before the question, which names it: Uninstall reads it all again, and does nothing
            // when it is not what was said)
            Operations.Removal how;
            PartitionInfo system, storage;
            string storageLabel;
            string refused = Operations.PlanRemoval(disk, image, out how, out system, out storage, out storageLabel);
            if (refused != null)
            {
                Note.Show(this, L.T("Remove LibreELEC Hades"), refused);
                return;
            }
            List<string> deleted = RemovalLines(disk, system, storage, how, storageLabel);
            Overwrite over = null;
            using (ConfirmForm confirm = AskRemove(disk, place == Place.Usb, deleted, how == Operations.Removal.WholeDisk,
                                                        how == Operations.Removal.Partitions && Films.On(disk)))
            {
                if (confirm.ShowDialog(this) != DialogResult.OK) return;
                if (confirm.Ticked) over = new Overwrite();
            }
            if (Test == null) AskClearPending();
            Log.Line("start uninstall: " + place + " disk " + disk.Number + " " + disk.Name + ", " + how + ": partitions " +
                     string.Join(", ", (how == Operations.Removal.WholeDisk ? disk.Partitions : new List<PartitionInfo> { system, storage })
                                           .ConvertAll(delegate(PartitionInfo p) { return "#" + p.Number + " (" + p.Size + " bytes)"; })) +
                     (over != null ? ", overwriting what it held" : ""));
            removing = true;
            overwriting = over;
            Run(delegate(object s, DoWorkEventArgs e) { e.Result = Operations.Uninstall(disk, image, Report, place, null, how, over); },
                delegate(object result)
                {
                    UpdateState();
                    Note.Show(this, L.T("LibreELEC Hades is removed"), (string)result);
                    LoadDisks();
                });
        }
    }
}
