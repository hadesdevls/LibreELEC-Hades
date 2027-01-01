// LibreELEC Hades installer for Windows: part of --selftest: what the first start finds answered (Setup.cs, PageSetup.cs), and the copy of the
// settings (Ext4Tree.cs, SettingsCopy.cs, PageCopy.cs), on the made-up storage of SettingsVectors.cs. What it writes is for whoever works on the
// program: in English.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Windows.Forms;

namespace Hades.Installer
{
    static partial class SelfTest
    {
        // The answers that the test of Hades itself has (tools/regress/boot/first_setup_test.py), and the SHA-256 of their file there
        static Setup AllAnswers()
        {
            return new Setup { Language = "es_es", TimeZone = "Europe/Madrid", Name = "salon", WifiName = "Casa Ñandú", WifiKey = "una clave = \"larga\"", Sharing = true,
                               SharingKey = "Clave.de_casa-1" };
        }

        const string AnswersSha256 = "4e508909146be85adb7e8080d4de8ca35bc08ee8e134fbe3d528302cd841b342";

        static void Answers(string directory)
        {
            byte[] all = AllAnswers().Compose();
            Check("the file of the answers is the one that Hades reads, byte for byte", all.Length == Setup.Bytes && Sha(all, 0, all.Length) == AnswersSha256);
            Check("... and with nothing answered, the one that the image has", Sha(new Setup().Compose(), 0, Setup.Bytes) ==
                  Sha(Encoding.ASCII.GetBytes(Setup.FirstLine.PadRight(Setup.Bytes, '\n')), 0, Setup.Bytes) && !new Setup().Any && AllAnswers().Any);

            // the limits, those of hades_setup.py
            string wide = new string('ñ', 16);
            var limits = new List<string>();
            Action<string, Func<string, bool>, string[], string[]> held = delegate(string what, Func<string, bool> takes, string[] yes, string[] no)
            {
                foreach (string s in yes) if (!takes(s)) limits.Add(what + " does not take " + s);
                foreach (string s in no) if (takes(s)) limits.Add(what + " takes " + s);
            };
            held("the name", Setup.NameOk, new[] { "tv", "living-room", "A1", new string('a', 63) }, new[] { "a", "-tv", "tv-", "la tv", "salón", "tv\n", new string('a', 64), "a.b" });
            held("the name of the Wi-Fi", Setup.WifiNameOk, new[] { "a", " Casa Ñandú ", wide, "=x=", "家" }, new[] { "", wide + "a", "a\nb", "a\u0085", "a\ud800", "\u007f" });
            held("the password of the Wi-Fi", Setup.WifiKeyOk, new[] { "12345678", new string('~', 63), " a b c d ", new string('F', 64) },
                 new[] { "1234567", new string('x', 64), "contraseña", "12345678\n", new string('0', 65) });
            held("the password of the folders", Setup.SharingKeyOk, new[] { "a.b_c-12", new string('Z', 32) }, new[] { "a.b_c-1", new string('Z', 33), "a b c d e", "aaaaaaa\n", "$aaaaaaa" });
            Check("what each answer may be is what Hades takes" + (limits.Count > 0 ? ": " + string.Join("; ", limits.ToArray()) : ""), limits.Count == 0);
            Check("an answer that is not complete is told: a password with no network, a name with a space; and one of folders that are not shared does not count",
                  !new Setup { WifiKey = "12345678" }.Fits && !new Setup { Name = "la tv" }.Fits && new Setup { SharingKey = "x" }.Fits && !new Setup { SharingKey = "x", Sharing = true }.Fits &&
                      Throws(delegate { new Setup { Name = "la tv" }.Compose(); }) && !new Setup { SharingKey = "x" }.Any);
            string fields = AllAnswers().Fields();
            Check("the log has which were answered and nothing of what they say (" + fields + ")", fields == "language timezone name wifi-name wifi-key sharing sharing-key");

            // the languages and the time zones
            bool codes = true, names = true;
            for (int i = 0; i < Setup.Languages.GetLength(0); ++i)
            {
                codes &= System.Text.RegularExpressions.Regex.IsMatch(Setup.Languages[i, 0], @"\A[a-z]{2,3}(_[a-z]{2})?(@latin)?\z");
                names &= Setup.Languages[i, 1].Length > 1;
            }
            Check("64 languages, each with a code and its own name", Setup.Languages.GetLength(0) == 64 && codes && names);
            var of = new[] { "en,en-US,US:en_gb", "en,sv-SE,SE:sv_se", "en,nb-NO,NO:nb_no", "en,de-DE,DE:en_gb", "en,th-TH,TH:en_gb", "es,es-ES,ES:es_es", "es,es-MX,MX:es_mx",
                             "es,es-UY,UY:es_ar", "de,de-AT,AT:de_de", "zh_tw,zh-TW,TW:zh_tw", "pt_br,pt-BR,BR:pt_br", "ja,ja-JP,JP:ja_jp", "ko,ko-KR,KR:ko_kr", "tr,tr-TR,TR:tr_tr",
                             "fr,fr-FR,FR:fr_fr", "fr,fr-CA,CA:fr_ca", "ar,ar-EG,EG:ar_sa", "he,he-IL,IL:he_il", "fa,fa-IR,IR:fa_ir", "fa,prs-AF,AF:fa_af", "en,ar-EG,EG:en_gb",
                             "en,sr-Latn-RS,RS:sr_rs@latin", "en,sr-Cyrl-RS,RS:sr_rs", "en,eo,US:eo", "en,mi-NZ,NZ:mi", "en,ast-ES,ES:ast_es", "en,el-GR,GR:el_gr" };
            string wrong = "";
            foreach (string s in of)
            {
                string[] parts = s.Split(':'), from = parts[0].Split(',');
                string got = Setup.LanguageOf(from[0], from[1], from[2]);
                if (got != parts[1]) wrong += " " + s + " gives " + got;
            }
            Check("the language of this PC is the one of the installer, that of its country where there are two, or that of Windows" + wrong, wrong.Length == 0);
            string[] zones = Zones.All;
            Check("418 time zones, each once and within the limits of Hades, shown by their place", zones.Length == 418 && zones.Distinct().Count() == 418 &&
                  zones.All(z => System.Text.RegularExpressions.Regex.IsMatch(z, @"\A[A-Za-z0-9_+-]{1,32}(/[A-Za-z0-9_+-]{1,32}){1,2}\z")) &&
                  Zones.Shown("America/Argentina/Buenos_Aires") == "Buenos Aires, America, Argentina" && Array.IndexOf(zones, "Europe/Madrid") >= 0);
            // (Windows brings the table since 2019; without it, nothing is said and the person chooses)
            string madrid = Zones.Of("Romance Standard Time", "ES");
            Check("the time zone of Windows by its name in every system (" + madrid + ")", madrid == null || madrid == "Europe/Madrid" && Zones.Of("Romance Standard Time", "FR") == "Europe/Paris" &&
                  Zones.Of("India Standard Time", "IN") == "Asia/Kolkata" && Zones.Of("FLE Standard Time", "UA") == "Europe/Kyiv" && Zones.Of("Argentina Standard Time", "AR") ==
                  "America/Argentina/Buenos_Aires" && Zones.Of("Not a zone", "ES") == null);

            // the image: where it takes them, and what changes in what is written
            foreach (string made in new[] { SettingsVectors.Storage1k, SettingsVectors.Storage4k })
            {
                string size = made == SettingsVectors.Storage1k ? "blocks of 1 KiB" : "blocks of 4 KiB";
                byte[] storage = Gunzip(made);
                SbSynth s = MakeSbImage(directory, "answers.img", false, false, false, false, true, null, false, storage);
                ImagePlan plan = Engine.Plan(s.Path, true, null, null);
                Check(size + ": the image says where it takes the answers", plan.Answers != null);
                if (plan.Answers == null) continue;
                List<Patch> without = Engine.Patches(plan, false, true, null, false), with = Engine.Patches(plan, false, true, null, false, null, null, null, AllAnswers());
                Check(size + ": with nothing answered, what is written is the same, byte for byte",
                      Digest(without) == Digest(Engine.Patches(plan, false, true, null, false, null, null, null, new Setup())) && with.Count == without.Count + plan.Answers.Runs.Count);
                byte[] before = WrittenStorage(plan, without), after = WrittenStorage(plan, with);
                string why;
                Ext4 fs = Ext4.Open(DiagFolder.Reader(after), after.Length, out why);
                Ext4File there = fs.Find(Setup.File, Setup.Bytes, out why);
                int changed = 0, outside = 0;
                for (int i = 0; i < after.Length; ++i)
                    if (after[i] != before[i])
                    {
                        ++changed;
                        if (!plan.Answers.Runs.Exists(r => i >= r[0] && i < r[0] + r[1])) ++outside;
                    }
                Check(size + ": the drive has them in their file, and nothing else changes (" + changed + " bytes)",
                      there != null && Sha(fs.ReadFile(there), 0, Setup.Bytes) == AnswersSha256 && changed > 0 && outside == 0);
                WriteResult r1;
                Check(size + ": the system partition does not change", WrittenSystem(plan, without, out r1).SequenceEqual(WrittenSystem(plan, with, out r1)));
                // an image that somebody has written answers in already is not written over them
                Buffer.BlockCopy(after, 0, s.Image, (int)(P2 * S), after.Length);
                File.WriteAllBytes(s.Path, s.Image);
                Check(size + ": an image with answers of somebody else in it takes none", Engine.Plan(s.Path, true, null, null).Answers == null);
                File.Delete(s.Path);
            }
            SbSynth old = MakeSbImage(directory, "answers.img", false, false, false, false);
            ImagePlan older = Engine.Plan(old.Path, true, null, null);
            Check("an image of before takes none, and nothing is written in its place", older.Answers == null &&
                  Throws(delegate { Engine.Patches(older, false, true, null, false, null, null, null, AllAnswers()); }));
            File.Delete(old.Path);
        }

        // ---- the window

        static void AnswersInTheWindow(string directory)
        {
            string file = Path.Combine(directory, "answers-window.img"), old = Path.Combine(directory, "answers-old.img");
            MainForm.TestData before = MainForm.Test;
            var data = new MainForm.TestData();
            data.Disks.Add(Make(3, "USB Flash Drive 32GB", 7, 29, 'X'));
            PartitionInfo system, storage;
            DiskInfo has = HadesDisk(5, '\0', out system, out storage);
            has.BusType = 7;
            has.HasHades = true;
            data.Disks.Add(has);
            MainForm.Test = data;
            var asked = new List<string>();
            string question = "";
            Operations.Asked = delegate(string what) { asked.Add(what); };
            var yes = new Timer { Interval = 40 };
            yes.Tick += delegate
            {
                foreach (Form f in Forms())
                {
                    var q = f as ConfirmForm;
                    if (q == null || !q.Visible) continue;
                    question = q.Said;
                    q.AnswerYes();
                }
            };
            yes.Start();
            try
            {
                foreach (string path in new[] { file, old })
                {
                    SbSynth s = MakeSbImage(directory, Path.GetFileName(path), false, false, false, false, true, null, false, path == file ? Gunzip(SettingsVectors.Storage1k) : null);
                    File.WriteAllText(path + ".sha256", Sha(s.Image, 0, s.Image.Length) + "  " + Path.GetFileName(path) + "\n");
                }
                using (var form = new MainForm(file))
                {
                    form.Show();
                    Pump(delegate { return !form.Scanning; }, 60);
                    form.SelectDisk(data.Disks[0]);
                    Check("the page is not made, and the image is not read through, for who does not open it", !form.WasOpened(Page.Setup) && !form.ImageRead);
                    form.ShowOptions();
                    form.Go(Page.Setup);
                    Pump(delegate { return !form.Scanning && form.ImageRead; }, 60);
                    Check("the page of what is left ready is of the installing (the bar says so), and it has the image read through", form.ImageRead && form.InstallIsHere && form.TakesAnswers == true);
                    form.Answers.WifiKey = "12345678"; // (a password with no network)
                    form.ShowInstall();
                    Check("something that is not complete is told, and the button waits (" + form.StatusText + ")", !form.GoReady && form.StatusText.Contains(L.T("Leave it ready")));
                    Setup all = AllAnswers();
                    form.Answers.Language = all.Language; form.Answers.WifiName = all.WifiName; form.Answers.WifiKey = all.WifiKey;
                    form.ShowOptions();
                    form.ShowInstall();
                    form.AnswersChanged();
                    Check("what is left ready is said on the panel (" + form.NoticeText + ")", form.GoReady && form.NoticeText.Contains("Left ready: language, Wi-Fi"));
                    form.PressGo();
                    Pump(delegate { return asked.Count > 0; }, 60);
                    Check("... in the question before it, without the password, and it goes to what writes (" + string.Join("", asked.ToArray()) + ")",
                          asked.Count == 1 && asked[0].EndsWith(", answers language wifi-name wifi-key", StringComparison.Ordinal) && question.Contains("Left ready for its first start: language, Wi-Fi.") &&
                              !question.Contains("larga"));
                    Pump(delegate { return true; }, 1);
                    form.HideDone();
                    form.SelectDisk(has);
                    Pump(delegate { return form.UpdateReady; }, 60);
                    asked.Clear();
                    question = "";
                    Check("for a drive that has Hades, nothing is said of it (" + form.NoticeText + ")", !form.NoticeText.Contains("Left ready"));
                    form.PressUpdate();
                    Pump(delegate { return asked.Count > 0; }, 60);
                    Check("... and an update takes none of it (" + string.Join("", asked.ToArray()) + ")", asked.Count == 1 && !asked[0].Contains(", answers ") && !question.Contains("Left ready"));
                    Pump(delegate { return true; }, 1);
                    form.HideDone();
                    // an image of before: it is said, and the install goes on without it
                    form.ChooseImageForTest(old);
                    Pump(delegate { return !form.Scanning; }, 60);
                    form.SelectDisk(data.Disks[0]);
                    Pump(delegate { return !form.Scanning && form.ImageRead && form.GoReady; }, 60);
                    asked.Clear();
                    Check("an image of before says that it does not take it, and can be installed (" + form.NoticeText + ")", form.GoReady && form.NoticeText.Contains(Setup.TooOld));
                    form.PressGo();
                    Pump(delegate { return asked.Count > 0; }, 60);
                    Check("... without it", asked.Count == 1 && !asked[0].Contains(", answers "));
                    Pump(delegate { return true; }, 1);
                }
            }
            finally
            {
                yes.Stop();
                yes.Dispose();
                Operations.Asked = null;
                MainForm.Test = before;
                ImageFile.Release();
                foreach (string path in new[] { file, old }) { File.Delete(path); File.Delete(path + ".sha256"); }
            }
        }

        // The two pages in every language: what is pressed or written in has a name, and nothing said there sends anybody away
        static void SetupPages()
        {
            string before = L.Language;
            MainForm.TestData was = MainForm.Test;
            var data = new MainForm.TestData();
            PartitionInfo system, storage;
            DiskInfo has = HadesDisk(5, '\0', out system, out storage);
            has.BusType = 7;
            has.HasHades = true;
            data.Disks.Add(has);
            MainForm.Test = data;
            var unnamed = new List<string>();
            var said = new HashSet<string>();
            int named = 0;
            try
            {
                foreach (string code in L.Codes)
                {
                    L.Language = code;
                    using (var form = new MainForm(null))
                    {
                        form.Show();
                        Pump(delegate { return true; }, 1);
                        for (int turn = 0; turn < 6; ++turn)
                        {
                            data.Copy = turn == 1 ? null : MadeCopy(turn);
                            if (turn > 1) form.Go(Page.Tools);
                            form.Go(turn == 0 ? Page.Setup : Page.Copy);
                            Control page = form.ToolShown;
                            for (Control c = page.GetNextControl(page, true); c != null; c = page.GetNextControl(c, true))
                            {
                                if (!c.Visible || !(c is ButtonBase || c is ListControl || c is LinkLabel || c is TextBoxBase)) continue;
                                if (string.IsNullOrEmpty((c.AccessibilityObject.Name ?? "").Trim())) unnamed.Add(code + ": " + c.GetType().Name + " at " + c.Bounds);
                                else ++named;
                            }
                            if (code == "en") Texts(page, said);
                        }
                    }
                }
            }
            finally { L.Language = before; MainForm.Test = was; }
            Check("the two pages: everything that is pressed or written in has a name for a screen reader (" + named + ")" +
                  (unnamed.Count > 0 ? "; NOT: " + string.Join("; ", unnamed.ToArray()) : ""), unnamed.Count == 0 && named > 20 * L.Codes.Length);
            string[] away = said.Where(SendsAway).ToArray();
            Check("... and no word of them sends anybody away (" + said.Count + " texts)" + (away.Length > 0 ? ": " + string.Join(" / ", away) : ""), away.Length == 0 && said.Count > 25);
        }

        // What there is to copy, made up: 2 it is all there; 3 Hades was not turned off; 4 it never started; 5 it was copied
        static SettingsCopy MadeCopy(int turn)
        {
            return new SettingsCopy { Files = turn == 4 ? 0 : 18342, Bytes = turn == 4 ? 0 : 1320L << 20, PutAway = turn != 3, LeftOut = turn == 2,
                                      Where = turn == 5 ? "E:\\Documents\\" + SettingsCopy.NameOf(new DateTime(2026, 12, 22, 5, 6, 7), true) : null };
        }

        static void CaptureSetup(string directory)
        {
            MainForm.TestData before = MainForm.Test;
            var data = new MainForm.TestData();
            PartitionInfo system, storage;
            DiskInfo stick = Make(3, "USB Flash Drive 32GB", 7, 29, 'X'), has = HadesDisk(4, '\0', out system, out storage);
            has.Name = "Samsung T7"; has.BusType = 7; has.HasHades = true;
            data.Disks.AddRange(new[] { stick, has });
            MainForm.Test = data;
            string file = Path.Combine(directory, "LibreELEC-Hades-test.img");
            try
            {
                foreach (bool older in new[] { false, true })
                {
                    SbSynth s = MakeSbImage(directory, Path.GetFileName(file), false, false, false, false, true, null, false, older ? null : Gunzip(SettingsVectors.Storage4k));
                    File.WriteAllText(file + ".sha256", Sha(s.Image, 0, s.Image.Length) + "  " + Path.GetFileName(file) + "\n");
                    using (var form = new MainForm(file))
                    {
                        form.Show();
                        Pump(delegate { return !form.Scanning; }, 180);
                        form.SelectDisk(stick);
                        form.ShowOptions();
                        form.Go(Page.Setup);
                        Pump(delegate { return !form.Scanning && form.ImageRead; }, 180);
                        if (older) { Save(form, Path.Combine(directory, "54-leave-ready-older-image.png")); break; }
                        Save(form, Path.Combine(directory, "51-leave-ready.png"));
                        Setup all = AllAnswers(), now = form.Answers;
                        now.Language = L.Language == "en" ? "en_gb" : "es_es"; now.TimeZone = all.TimeZone; now.Name = all.Name; now.WifiName = all.WifiName; now.WifiKey = all.WifiKey;
                        now.Sharing = true;
                        form.Go(Page.Tools);
                        form.Go(Page.Setup);
                        Save(form, Path.Combine(directory, "52-leave-ready-filled.png"));
                        form.ShowOptions();
                        Save(form, Path.Combine(directory, "53-options-left-ready.png"));
                        form.ShowInstall();
                        Pump(delegate { return form.GoReady; }, 60);
                        Save(form, Path.Combine(directory, "55-install-left-ready.png"));
                        form.Go(Page.Tools);
                        Save(form, Path.Combine(directory, "56-tools.png"));
                        foreach (int turn in new[] { 1, 2, 3, 4, 5 })
                        {
                            data.Copy = turn == 1 ? null : MadeCopy(turn);
                            form.Go(Page.Tools);
                            form.Go(Page.Copy);
                            Save(form, Path.Combine(directory, new[] { "57-copy-looking", "58-copy", "59-copy-turn-off-first", "60-copy-start-first", "61-copy-made" }[turn - 1] + ".png"));
                        }
                    }
                    ImageFile.Release();
                }
            }
            finally
            {
                MainForm.Test = before;
                ImageFile.Release();
                foreach (string f in new[] { file, file + ".sha256" }) File.Delete(f);
            }
        }

        // ---- the copy of the settings

        static byte[] OpenCopy(byte[] file, string password)
        {
            string text = Encoding.ASCII.GetString(file, 0, SettingsCopy.Head);
            Func<string, string> said = delegate(string field)
            {
                foreach (string line in text.Split('\n')) if (line.StartsWith(field + ": ", StringComparison.Ordinal)) return line.Substring(field.Length + 2);
                return "";
            };
            Func<string, byte[]> hex = h => Enumerable.Range(0, h.Length / 2).Select(i => Convert.ToByte(h.Substring(2 * i, 2), 16)).ToArray();
            byte[] macKey, keys;
            SettingsCopy.Keys(password, hex(said("salt")), Der.Slice(file, SettingsCopy.Head + 8, SettingsCopy.Head + 16), int.Parse(said("iterations")), out macKey, out keys);
            using (var mac = new HMACSHA256(macKey))
                if (Words.Hex(mac.ComputeHash(file, SettingsCopy.Head, file.Length - SettingsCopy.Head)).ToLowerInvariant() != said("mac")) return null;
            using (var aes = Aes.Create())
            using (ICryptoTransform open = aes.CreateDecryptor(Der.Slice(keys, 0, 32), Der.Slice(keys, 32, 48)))
                return Unzip(open.TransformFinalBlock(file, SettingsCopy.Head + 16, file.Length - SettingsCopy.Head - 16));
        }

        static byte[] Unzip(byte[] packed)
        {
            using (var gz = new GZipStream(new MemoryStream(packed), CompressionMode.Decompress))
            using (var to = new MemoryStream())
            {
                gz.CopyTo(to);
                return to.ToArray();
            }
        }

        static void Copies(string directory)
        {
            string into = Path.Combine(directory, "copies");
            if (Directory.Exists(into)) Directory.Delete(into, true);
            Directory.CreateDirectory(into);
            DateTime now = new DateTime(2026, 12, 22, 5, 6, 7);
            // (RFC 7914, 11: PBKDF2-HMAC-SHA256 of "passwd" with "salt", one turn; and of "Password" with "NaCl", 80000)
            byte[] a, b;
            SettingsCopy.Keys("passwd", Encoding.ASCII.GetBytes("saltsalt"), Encoding.ASCII.GetBytes("saltsalt"), 1000, out a, out b);
            Check("the two keys of a password, with the same salt, start the same (they are one function)", a.Length == 32 && b.Length == 48 && b.Take(32).SequenceEqual(a));
            foreach (string made in new[] { SettingsVectors.Storage1k, SettingsVectors.Storage4k })
            {
                string size = made == SettingsVectors.Storage1k ? "blocks of 1 KiB" : "blocks of 4 KiB";
                byte[] storage = Gunzip(made);
                SettingsCopy c = SettingsCopy.Of(new MemoryStream(storage, false), storage.Length, null);
                Check(size + ": what there is to copy is counted (" + c.Files + " files, " + c.Bytes + " bytes), and the data of Docker stays",
                      c.PutAway && c.Files == SettingsVectors.Files && c.Bytes == SettingsVectors.Bytes && c.LeftOut);
                var steps = new List<int>();
                c.Write(into, null, now, steps.Add, null);
                byte[] tar = Unzip(File.ReadAllBytes(c.Where));
                string sum = Sha(tar, 0, tar.Length);
                if (sum != SettingsVectors.TarSha256) File.WriteAllBytes(Path.Combine(directory, "wrong.tar"), tar);
                Check(size + ": the .tar is the one that Python writes of the same folder, byte for byte (" + tar.Length + " bytes)", sum == SettingsVectors.TarSha256);
                Check(size + ": its name, and the progress goes on to its end", Path.GetFileName(c.Where) == "LibreELEC-Hades-settings-2026-12-22-05.06.07.tar.gz" && steps.Count > 3 && steps.Last() == 1000 &&
                      steps.SequenceEqual(steps.OrderBy(x => x)));
                Check(size + ": a file that is there is not written over", Throws(delegate { c.Write(into, null, now, null, null); }) && File.ReadAllBytes(c.Where).Length > 0);
                File.Delete(c.Where);
            }
            byte[] one = Gunzip(SettingsVectors.Storage1k);
            SettingsCopy copy = SettingsCopy.Of(new MemoryStream(one, false), one.Length, null);
            const string password = "mañana llueve";
            copy.Write(into, password, now, null, null);
            byte[] file = File.ReadAllBytes(copy.Where), opened = OpenCopy(file, password);
            Check("with a password: it opens, with the same .tar inside", opened != null && Sha(opened, 0, opened.Length) == SettingsVectors.TarSha256 && copy.Where.EndsWith(".hades-copy", StringComparison.Ordinal));
            Check("... with its letters typed in another way too, and with another password not", OpenCopy(file, password.Normalize(NormalizationForm.FormD)) != null && OpenCopy(file, password + " ") == null);
            file[file.Length / 2] ^= 1;
            Check("... and one byte changed is told", OpenCopy(file, password) == null);
            string text = Encoding.ASCII.GetString(file, 0, 1024);
            Check("its text says what it is and how it is opened, and not the password", text.StartsWith("LibreELEC Hades settings copy 1\n", StringComparison.Ordinal) && text.Contains("openssl enc -d -aes-256-cbc") &&
                  text.EndsWith("\n", StringComparison.Ordinal) && !text.Contains("llueve"));
            byte[] head = SettingsCopy.HeadOf(600000, Enumerable.Range(0, 16).Select(x => (byte)x).ToArray(), Enumerable.Range(0, 32).Select(x => (byte)x).ToArray());
            Check("... and is the one that the installer for Linux writes", Sha(head, 0, head.Length) == "4ef961ab172c6dc1f3832cd22ab4a25e9e7586bb5d8afbc33c94e44ad95045c9");
            // (kept for the test of the other side, which opens it with the program of Hades and with openssl)
            string kept = Path.Combine(directory, "windows.hades-copy");
            File.Delete(kept);
            File.Move(copy.Where, kept);

            // nothing is left where it cannot be whole
            int turns = 0;
            Check("one that is stopped leaves nothing", Throws(delegate { copy.Write(into, null, now, null, delegate { return ++turns > 40; }); }) && Directory.GetFiles(into).Length == 0);
            var away = new List<string>();
            Action<string, Action<byte[]>> spoiled = delegate(string what, Action<byte[]> change)
            {
                byte[] bad = (byte[])one.Clone();
                change(bad);
                bool told = false, putAway = true;
                try
                {
                    SettingsCopy c = SettingsCopy.Of(new MemoryStream(bad, false), bad.Length, null);
                    putAway = c.PutAway;
                    if (putAway) c.Write(into, null, now, null, null);
                }
                catch (Exception e) { told = e is InvalidDataException; }
                if ((!told && putAway) || Directory.GetFiles(into).Length > 0) away.Add(what);
            };
            Func<string, long> inode = delegate(string path)
            {
                string why;
                Ext4 fs = Ext4.Open(DiagFolder.Reader(one), one.Length, out why);
                Ext4Node n = fs.Node(2);
                foreach (string part in path.Split('/')) n = fs.Node(fs.List(n).Find(e => e.Key == part).Value);
                return fs.InodeOffset(n.Number);
            };
            long settings = inode(".kodi/userdata/guisettings.xml"), kodi = inode(".kodi"), userdata = inode(".kodi/userdata"), pieces = inode(".kodi/pieces");
            spoiled("a journal that waits", x => x[1024 + 0x60] |= 4);
            spoiled("files to forget", x => x[1024 + 0x66] |= 1);
            spoiled("a system that was left with errors", x => x[1024 + 0x3A] = 2);
            spoiled("a folder inside itself", delegate(byte[] x) { Buffer.BlockCopy(x, (int)kodi + 0x28, x, (int)userdata + 0x28, 60); });
            spoiled("data in the inode", x => x[settings + 0x23] |= 0x10);
            spoiled("a list of data that is not one", x => x[settings + 0x28] = 0);
            spoiled("data past the end of the drive", x => x[settings + 0x28 + 12 + 7] = 0x7F);
            spoiled("a list of data deeper than it says", x => x[pieces + 0x28 + 6] = 3);
            spoiled("a file that is encrypted there", x => x[settings + 0x21] |= 8);
            spoiled("a size that cannot be", x => x[settings + 0x6F] = 0xFF);
            Check("a storage that was not put away, or that is not sane, gives no copy" + (away.Count > 0 ? ": BUT " + string.Join(", ", away.ToArray()) : ""), away.Count == 0);
            Directory.Delete(into);
        }
    }
}
