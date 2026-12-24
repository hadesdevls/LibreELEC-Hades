// LibreELEC Hades installer for Windows: the question before something is written.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Windows.Forms;

namespace Hades.Installer
{
    // "Type ERASE to go on."
    sealed class ConfirmForm : Sheet
    {
        readonly TextBox box = new TextBox();
        readonly PillButton ok = new PillButton(), cancel = new PillButton();
        readonly Say what = new Say();
        readonly ThemedCheck also = new ThemedCheck();
        readonly string word;
        readonly string shown = "";     // what the card and the bars say

        // word: what has to be typed before the button of the action can be pressed. null: nothing is typed
        // (a second question about something that was confirmed that way already), and it is Cancel that
        // the Enter key presses.
        // disk: the one that it is about, on its card; now and after: what it holds and what it will hold (either may be null).
        // more, moreDetail: something else that can be asked for here, with a switch that starts off (Ticked); null: nothing.
        public ConfirmForm(string title, bool danger, string details, string word, string action, DiskInfo disk = null, DiskBar now = null, DiskBar after = null,
                           string more = null, string moreDetail = "")
            : base(title, details.Length > 700 ? 760 : 600)
        {
            bool typed = word != null;
            this.word = word;
            what.Text = details;
            what.ForeColor = Ui.Soft;
            int rest = Ui.S((typed ? 16 + 26 + 52 : 0) + 20 + 48 + 24), from = HeadFoot, switchHigh = 0;
            if (more != null)
            {
                also.Font = Ui.F(16.5f, "medium");
                also.Text = more;
                also.Detail = moreDetail;
                also.Width = Ui.S(Inner);
                switchHigh = Ui.S(also.Needed(48));
                rest += switchHigh + Ui.S(12);
            }
            if (disk != null)
            {
                var card = new DiskCard();
                card.Shown = disk;
                card.SetBounds(Ui.S(Edge), from, Ui.S(Inner), Ui.S(DriveList.Card));
                Controls.Add(card);
                from = card.Bottom + Ui.S(14);
                shown = card.AccessibleName + "\r\n";
                foreach (DiskBar bar in new[] { now, after })
                {
                    if (bar == null) continue;
                    shown += bar.AccessibleName + "\r\n";
                    // (on a display where they would leave the words no room, the words, which say the same, are enough)
                    if (Most() < Ui.S(700)) { bar.Dispose(); continue; }
                    bar.SetBounds(Ui.S(Edge), from, Ui.S(Inner), Ui.S(DiskBar.High));
                    Controls.Add(bar);
                    from = bar.Bottom + Ui.S(10);
                }
                from += Ui.S(2);
            }
            int y = Put(what, from, rest);
            if (more != null)
            {
                y += Ui.S(12);
                also.SetBounds(Ui.S(Edge), y, Ui.S(Inner), switchHigh);
                Controls.Add(also);
                y += switchHigh;
            }
            if (typed)
            {
                var ask = new Say();
                ask.Text = L.F("To continue, type {0}:", word);
                ask.Font = Ui.F(16.5f, "medium");
                ask.ForeColor = Ui.Text;
                y += Ui.S(16);
                ask.SetBounds(Ui.S(Edge), y, Ui.S(Inner), Ui.S(24));
                Controls.Add(ask);
                y += Ui.S(26);
                // (the box where it is typed is that of Windows, inside a capsule)
                var frame = new Box();
                frame.Radius = 26;
                frame.BackColor = Ui.Field;
                frame.SetBounds(Ui.S(Edge), y, Ui.S(Inner), Ui.S(52));
                box.Font = Ui.Plain(19f);
                box.BorderStyle = BorderStyle.None;
                box.BackColor = Ui.Field;
                box.ForeColor = Ui.Text;
                box.CharacterCasing = CharacterCasing.Upper;
                box.AccessibleName = ask.Text;
                box.TextChanged += delegate { ok.Enabled = L.Typed(box.Text, word); };
                box.SetBounds(Ui.S(22), (Ui.S(52) - box.PreferredHeight) / 2, Ui.S(Inner - 44), box.PreferredHeight);
                frame.Controls.Add(box);
                frame.Click += delegate { box.Focus(); };
                Controls.Add(frame);
                y += Ui.S(52);
            }
            ok.Text = action;
            ok.Enabled = !typed;
            ok.DialogResult = DialogResult.OK;
            cancel.Text = L.T("Cancel");
            cancel.DialogResult = DialogResult.Cancel;
            ClientSize = new Size(Ui.S(Wide), Buttons(ok, cancel, y + Ui.S(20), danger));
            AcceptButton = typed ? ok : cancel;
            CancelButton = cancel;
            if (!typed) ActiveControl = cancel;
            else ActiveControl = box;
        }

        // (for the tests) whether the button of the action can be pressed without typing anything, whether
        // the Enter key presses it, and what the question says
        // (the Enter key presses the button that has the focus, and where none has it, the default one)
        public bool ActionReady { get { return ok.Enabled; } }
        public bool EnterActs { get { return AcceptButton == ok && ActiveControl != cancel; } }
        public bool EnterCancels { get { return AcceptButton == cancel && ActiveControl == cancel; } }
        public string Said { get { return shown + what.Text + (also.Text.Length > 0 ? "\r\n" + also.Text + "\r\n" + also.Detail : ""); } }
        // What else is asked for: the switch, as the person leaves it
        public bool Ticked { get { return also.Checked; } }
#if HADES_TESTS
        // ... and the answer of a person who wants it: the word is typed and the button pressed. What was typed.
        public void Tick() { also.Checked = true; }
        public string AnswerYes()
        {
            if (word != null) box.Text = word;
            ok.PerformClick();
            return word ?? "(nothing)";
        }
#endif
    }
}
