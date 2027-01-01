// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// verdict_test.cpp: the sentence of the overview page of the player information and the frames that Kodi loses
// (xbmc/utils/HadesPlayerInfo.h of the Kodi tree: CLostFrames, Notes(), Decide()), with the counters that Kodi keeps
// (dropped by the video player, skipped by the renderer) sampled twice a second as the window system does:
//  - sustained loss in steady playback changes the sentence, named by what lost the frames (the case of the audit: 4
//    dropped and 8 skipped every 10 s at 59.94 Hz), or by the graphics where they are busy;
//  - a start, a seek, a pause, a new mode, a one-off burst, losses a minute apart, a gap while the page was closed, and
//    a new video never change it; what is lost while the stream buffers is a note of its own, not a fault;
//  - a display rate that does not fit the video keeps its own sentence (its cadence skips frames);
//  - with no frame lost, the sentence is what it was (the other causes, in their order);
//  - (3.0.1) a picture or two of native Dolby Vision not shown, once, is not said; the heading of an SDR video in HDR10
//    and of an HDR10 one whose light is fitted to the display do not say that it goes out as it was made; what each eye
//    gets of a 3D output.
// Prints a line per failed check and PASSED or FAILED (n) last.
#include "utils/HadesPlayerInfo.h"

#include <cstdio>
#include <string>

using namespace KODI::UTILS::PLAYERINFO;

static int failed = 0;
static void expect(bool ok, const std::string& what)
{
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failed;
  }
}

namespace
{
// a player that loses `dropped` and `skipped` frames every 10 s, evenly, sampled twice a second from `from` to `to`
struct Player
{
  CLostFrames lost;
  int dropped = 0;
  int skipped = 0;
  double fracD = 0, fracS = 0;
  void Play(double from, double to, double dropPer10, double skipPer10, bool buffering = false)
  {
    for (double t = from; t < to - 1e-9; t += 0.5)
    {
      fracD += dropPer10 / 20.0;
      fracS += skipPer10 / 20.0;
      while (fracD >= 1.0)
      {
        ++dropped;
        fracD -= 1.0;
      }
      while (fracS >= 1.0)
      {
        ++skipped;
        fracS -= 1.0;
      }
      lost.Sample(t, dropped, skipped, buffering);
    }
  }
};

SummaryInput Input(const CLostFrames::Lost& l)
{
  SummaryInput in;
  in.video = true;
  in.source = "hdr10";
  in.signal = "pq";
  in.rateFit = "exact";
  in.dropped = l.dropped;
  in.skipped = l.skipped;
  in.lostSustained = l.sustained;
  in.bufferingLost = l.bufferingSustained;
  return in;
}
} // namespace

int main()
{
  {
    // steady loss, as in the audit: 4 dropped and 8 skipped every 10 s; a video that started (Restart) at 0
    Player p;
    p.lost.Restart(0.0);
    p.Play(0.0, 10.0, 4, 8);
    CLostFrames::Lost l = p.lost.Window(10.0);
    expect(!l.sustained, "the first seconds after the start are left out, and one part of the window is not sustained");
    p.Play(10.0, 30.0, 4, 8);
    l = p.lost.Window(30.0);
    expect(l.sustained && l.dropped >= 8 && l.skipped >= 16, "steady loss over two parts: sustained (" +
                                                                    std::to_string(l.dropped) + " dropped, " +
                                                                    std::to_string(l.skipped) + " skipped)");
    const Summary s = Decide(Input(l));
    expect(s.state == Severity::WARN && s.code == "frames_skipped" && s.arg == std::to_string(l.skipped) &&
               s.todo == "system" && s.more == 1,
           "the sentence says the frames skipped first (the larger), the dropped ones as one more (" + s.code + ")");
    SummaryInput busy = Input(l);
    busy.gpuBusy = 97;
    const Summary g = Decide(busy);
    expect(g.code == "frames_gpu" && g.arg == "97" && g.more == 0, "with the graphics busy: they are named (" +
                                                                         g.code + " " + g.arg + ")");
    busy.gpuBusy = 60;
    expect(Decide(busy).code == "frames_skipped", "graphics that are not busy are not blamed");
    SummaryInput mismatch = Input(l);
    mismatch.rateFit = "mismatch";
    const Summary m = Decide(mismatch);
    expect(m.code == "rate_mismatch" && m.more == 0,
           "a display rate that does not fit the video keeps its own sentence (" + m.code + ")");
    // the loss stops: the window empties, and the sentence is OK again
    p.Play(30.0, 61.0, 0, 0);
    l = p.lost.Window(61.0);
    expect(!l.sustained && l.dropped + l.skipped == 0, "30 s without a loss: nothing left");
    expect(Decide(Input(l)).code == "ok", "... and the sentence is OK");
  }
  {
    // a seek in the middle of steady playback with no loss: the burst of the seek is left out
    Player p;
    p.lost.Restart(0.0);
    p.Play(0.0, 20.0, 0, 0);
    p.lost.Restart(20.0); // the renderer's queue emptied
    p.Play(20.0, 24.0, 30, 30); // Kodi drops and skips while it finds its pace
    p.Play(24.0, 40.0, 0, 0);
    expect(!p.lost.Window(40.0).sustained && p.lost.Window(40.0).dropped == 0,
           "the frames lost in the seconds after a seek are not counted");
  }
  {
    // a pause: every sample paused restarts the settling, and the resume is left out
    Player p;
    p.lost.Restart(0.0);
    p.Play(0.0, 10.0, 0, 0);
    for (double t = 10.0; t < 20.0; t += 0.5)
      p.lost.Restart(t); // paused
    p.Play(20.0, 23.0, 20, 20); // the resume
    p.Play(23.0, 40.0, 0, 0);
    expect(!p.lost.Window(40.0).sustained, "the frames lost as playback resumes are not counted");
  }
  {
    // a one-off burst in steady playback, and losses a minute apart: never sustained
    Player p;
    p.lost.Restart(0.0);
    p.Play(0.0, 20.0, 0, 0);
    p.Play(20.0, 20.5, 200, 0); // ten frames at once
    p.Play(20.5, 45.0, 0, 0);
    expect(!p.lost.Window(45.0).sustained && p.lost.Window(45.0).dropped == 10,
           "a burst of frames in one part of the window: counted, not sustained");
    expect(Decide(Input(p.lost.Window(45.0))).code == "ok", "... and the sentence stays OK");
    Player q;
    q.lost.Restart(0.0);
    for (int minute = 0; minute < 3; ++minute)
    {
      const double t0 = 10.0 + minute * 60.0;
      q.Play(t0, t0 + 0.5, 20, 20);
      q.Play(t0 + 0.5, t0 + 60.0, 0, 0);
      expect(!q.lost.Window(t0 + 60.0).sustained, "two frames lost a minute apart: never sustained");
    }
  }
  {
    // losses while the stream buffers: a note of their own, not the fault of the PC
    Player p;
    p.lost.Restart(0.0);
    p.Play(0.0, 10.0, 0, 0);
    p.Play(10.0, 40.0, 6, 6, true);
    const CLostFrames::Lost l = p.lost.Window(40.0);
    expect(!l.sustained && l.bufferingSustained && l.dropped == 0 && l.buffering > 0,
           "lost while buffering: counted apart, not as steady loss");
    const Summary s = Decide(Input(l));
    expect(s.state == Severity::NOTE && s.code == "frames_buffering",
           "the sentence says the stream was buffering, as a note (" + s.code + ")");
  }
  {
    // a source that brings less than the video takes: said before the frames lost while it buffers, with another
    // version as what to do; after what is wrong with the output, which another version does not mend
    SummaryInput in = Input(CLostFrames::Lost{});
    in.sourceShort = true;
    in.bufferingLost = true;
    Summary s = Decide(in);
    expect(s.state == Severity::WARN && s.code == "source_slow" && s.arg.empty() && s.todo == "lowerbitrate",
           "a source that brings less than the video takes: said, with what to do (" + s.code + ", " + s.todo + ")");
    expect(Notes(in).size() == 2 && Notes(in)[1].code == "frames_buffering",
           "... and the frames lost while the stream buffers stay a note after it");
    in.hdrNotSent = "nostatic";
    s = Decide(in);
    expect(s.code == "hdr_not_sent", "... and the display not told of HDR comes first (" + s.code + ")");
  }
  {
    // a gap (the page was closed) and another video (counters that went back): nothing across them
    Player p;
    p.lost.Restart(0.0);
    p.Play(0.0, 10.0, 0, 0);
    p.dropped += 500; // lost while the page was closed
    p.Play(70.0, 72.0, 0, 0);
    expect(p.lost.Window(72.0).dropped == 0, "what was lost while the page was closed is not of the last seconds");
    p.dropped = 0;
    p.skipped = 0;
    p.Play(72.0, 80.0, 0, 0);
    expect(p.lost.Window(80.0).dropped == 0 && p.lost.Window(80.0).skipped == 0,
           "counters that went back (another video): nothing negative, nothing counted");
  }
  {
    // with no frame lost, the sentence is what it was: the other causes, in their order
    SummaryInput in;
    in.video = true;
    in.source = "dolbyvision";
    in.dvState = "native";
    in.signal = "dv";
    in.rateFit = "exact";
    expect(Decide(in).code == "ok" && Decide(in).state == Severity::OK, "nothing lost: OK, as before");
    in.failed = 3;
    in.stepLevel = 1;
    const Summary s = Decide(in);
    expect(s.code == "frames_failed" && s.more == 1, "the frames of native Dolby Vision not shown: as before");
    in.failed = 0;
    in.stepLevel = 0;
    in.dropped = 3; // counted, but not sustained
    expect(Decide(in).code == "ok", "frames lost but not sustained: the sentence stays OK");
    // Hades (3.0.1): one picture not shown, in a film of two hours, is no fault to announce; one after another is
    in.failed = 1;
    expect(Decide(in).code == "ok" && Notes(in).empty(), "one picture of native Dolby Vision not shown, once: nothing said");
    in.failed = 2;
    expect(Notes(in).empty(), "... nor two");
    in.failedBefore = 1;
    in.failed = 1;
    expect(Decide(in).code == "frames_failed" && Decide(in).state == Severity::WARN,
           "one now and one in the 10 s before: said");
    in.failed = 0;
    in.failedBefore = 5;
    expect(Notes(in).empty(), "none now: nothing said any more");
  }
  {
    // Hades (3.0.1): the heading says "as the film was made" only of what goes out so
    SummaryInput in;
    in.video = true;
    in.rateFit = "exact";
    in.signal = "pq";
    in.source = "sdr";
    expect(HeadCode(in) == "sdr_as_hdr10", "an SDR video in HDR10 (" + HeadCode(in) + ")");
    in.source = "hdr10";
    expect(HeadCode(in) == "hdr10", "an HDR10 video as it is (" + HeadCode(in) + ")");
    in.hdr10Adapted = true;
    expect(HeadCode(in) == "hdr10_adapted", "... and with its light fitted to the display (" + HeadCode(in) + ")");
    in.source = "hdr10plus";
    in.hdr10PlusNotSent = "display";
    expect(HeadCode(in) == "hdr10plus_hdr10", "an HDR10+ video as HDR10, adapted or not (" + HeadCode(in) + ")");
    in.source = "sdr";
    in.signal = "sdr";
    expect(HeadCode(in) == "sdr", "an SDR video as SDR (" + HeadCode(in) + ")");
    // (3.1) ... and in Dolby Vision, which is not the native Dolby Vision of a film
    in.signal = "dv";
    expect(HeadCode(in) == "sdr_as_dv", "an SDR video in Dolby Vision (" + HeadCode(in) + ")");
    for (const char* source : {"dolbyvision", "hdr10", "hdr10plus", "hlg"})
    {
      in.source = source;
      expect(HeadCode(in) == "dv", std::string(source) + " in Dolby Vision (" + HeadCode(in) + ")");
    }
    in.source = "sdr";
    in.dvState = "native";
    expect(HeadCode(in) == "dv", "native Dolby Vision, whatever the stream says of itself (" + HeadCode(in) + ")");
  }
  {
    // Hades (3.0.1): what each eye gets of a 3D output
    expect(EyeOfOutput("fp", 1920, 1080) == "1920x1080", "frame packing: the whole picture");
    expect(EyeOfOutput("sbs", 3840, 2160) == "1920x2160" && EyeOfOutput("sidebyside", 1920, 1080) == "960x1080",
           "side by side, told to the display or not: half the columns");
    expect(EyeOfOutput("tab", 3840, 2160) == "3840x1080" && EyeOfOutput("overunder", 1920, 1080) == "1920x540",
           "top and bottom, told to the display or not: half the lines");
    expect(EyeOfOutput("", 3840, 2160).empty() && EyeOfOutput("other", 3840, 2160).empty() &&
               EyeOfOutput("fp", 0, 0).empty(),
           "nothing in 2D, for another layout, or without a mode");
  }
  {
    // Hades: an HDR10+ video that "Play HDR10+ videos as Dolby Vision", on, did not send as Dolby Vision: the note of each
    // of the four causes and what to do; none where the setting is off, where it went out as Dolby Vision, or for
    // another video
    SummaryInput h;
    h.video = true;
    h.source = "hdr10plus";
    h.signal = "hdr10plus";
    const auto one = [](const SummaryInput& in, const char* arg, const char* todo)
    {
      const std::vector<Note> notes = Notes(in);
      return notes.size() == 1 && notes[0].code == "hdr10plus_not_dv" && notes[0].arg == arg &&
             notes[0].todo == todo && notes[0].severity == Severity::NOTE;
    };
    h.hdr10PlusAsDv = "hdr10plus";
    expect(one(h, "hdr10plus", "dvthisvideo"), "HDR10+ not as Dolby Vision, the display takes HDR10+: said, with Dolby "
                                               "Vision for this video");
    const Summary s = Decide(h);
    expect(s.state == Severity::NOTE && s.code == "hdr10plus_not_dv" && s.arg == "hdr10plus" && s.todo == "dvthisvideo",
           "... it is the sentence of the page");
    h.hdr10PlusAsDv = "choice";
    expect(one(h, "choice", "choice"), "HDR10+ not as Dolby Vision, another output chosen for the video: said");
    h.signal = "pq";
    h.hdr10PlusAsDv = "nodv";
    h.dvReason = "nodv";
    expect(one(h, "nodv", "tv"), "HDR10+ not as Dolby Vision, a display without Dolby Vision: said, the TV input to check");
    h.dvReason = "rate";
    expect(one(h, "nodv", "mode"), "HDR10+ not as Dolby Vision, no mode that carries it: said, the mode to check");
    h.hdr10PlusAsDv = "off";
    expect(Notes(h).empty(), "HDR10+ not as Dolby Vision with the setting off: nothing said");
    h.hdr10PlusAsDv = "";
    expect(Notes(h).empty(), "HDR10+ with nothing decided: nothing said");
    h.hdr10PlusAsDv = "nodv";
    h.signal = "dv";
    expect(Notes(h).empty(), "HDR10+ sent as Dolby Vision: nothing said of it");
    h.signal = "pq";
    h.source = "hdr10";
    expect(Notes(h).empty(), "an HDR10 video: nothing said of HDR10+");
    // Hades (3.0, issue #56): an HDR10+ video that goes out as HDR10: the heading says so, never "HDR10+", with why, and
    // with the setting that would carry the data of its scenes where there is one
    SummaryInput n;
    n.video = true;
    n.source = "hdr10plus";
    n.signal = "pq";
    n.rateFit = "exact";
    n.hdr10PlusAsDv = "off";
    expect(HeadCode(n) == "hdr10plus" && Notes(n).empty(),
           "HDR10+ on its way out, or with no reason known: as before");
    const auto sent = [](const SummaryInput& in, const char* arg, const char* todo)
    {
      const std::vector<Note> notes = Notes(in);
      return HeadCode(in) == "hdr10plus_hdr10" && notes.size() == 1 && notes[0].code == "hdr10plus_not_sent" &&
             notes[0].arg == arg && notes[0].todo == todo && notes[0].severity == Severity::NOTE &&
             Decide(in).state == Severity::NOTE && Decide(in).code == "hdr10plus_not_sent";
    };
    for (const char* why : {"display", "driver", "displayport", "layout", "version"})
    {
      n.hdr10PlusNotSent = why;
      n.dvReachable = n.hdr10PlusDpOffered = false;
      expect(sent(n, why, ""), std::string("HDR10+ sent as HDR10, ") + why + ": said, with nothing to do here");
      n.hdr10PlusDpOffered = true;
      const bool dp = n.hdr10PlusNotSent == "displayport";
      expect(sent(n, why, dp ? "hdr10plusdp" : ""), "... HDR10+ over DisplayPort only where that is what keeps it");
      n.dvReachable = true;
      const bool layout = n.hdr10PlusNotSent == "layout";
      expect(sent(n, why, layout ? "" : "hdr10plusdv"),
             "... and Dolby Vision first, where the display takes it, but not in 3D");
      n.hdr10PlusAsDv = "choice";
      const std::vector<Note> notes = Notes(n);
      expect(notes.size() == 2 && notes[0].code == "hdr10plus_not_dv" && notes[1].code == "hdr10plus_not_sent" &&
                 notes[1].todo == (dp ? "hdr10plusdp" : ""),
             "... not where another output was chosen for the video, which is said first");
      n.hdr10PlusAsDv = "off";
    }
    n.signal = "hdr10plus";
    expect(HeadCode(n) == "hdr10plus" && Notes(n).empty(), "HDR10+ sent as HDR10+: the heading and nothing to say");
    n.signal = "dv";
    expect(HeadCode(n) == "dv" && Notes(n).empty(), "... and sent as Dolby Vision");
    n.signal = "pq";
    n.source = "hdr10";
    expect(HeadCode(n) == "hdr10" && Notes(n).empty(), "... and an HDR10 video is HDR10");
    // a Dolby Vision video on a display that takes HDR10+ and no Dolby Vision, sent as HDR10+: the page says that the
    // display offers no Dolby Vision (as before)
    SummaryInput d;
    d.video = true;
    d.source = "dolbyvision";
    d.signal = "hdr10plus";
    d.dvReason = "lltarget";
    const auto sl = Decide(d);
    expect(sl.code == "dv_not_native" && sl.arg == "lltarget" && sl.todo == "llpeak",
           "a display that gives no peak for Low-Latency: what to do is to give it by hand");
    d.dvReason = "nodv";
    const Summary sd = Decide(d);
    expect(sd.state == Severity::WARN && sd.code == "dv_not_native" && sd.arg == "nodv" && sd.todo == "tv",
           "Dolby Vision on a display with HDR10+ and without Dolby Vision: the display has none, said");
  }
  {
    SummaryInput in;
    in.video = true;
    in.source = "dolbyvision";
    in.dvState = "native";
    in.signal = "sdr";
    const auto conflict = Decide(in);
    expect(conflict.head == "else" && conflict.code == "unknown_output" &&
               conflict.state == Severity::NOTE && conflict.todo.empty() && conflict.more == 0,
           "the driver reports SDR for native output: keep the heading neutral");
    in.signal.clear();
    expect(Decide(in).head == "dv" && Notes(in).empty(),
           "an absent signal reading does not contradict native output");
    in.source = "hdr10plus";
    in.hdr10PlusOver = "always";
    in.signal = "pq";
    const auto plus = Decide(in);
    expect(plus.head == "else" && plus.code == "unknown_output" && plus.more == 0,
           "the driver reports HDR10: do not say that HDR10+ went out as Dolby Vision");
  }

  {
    // Hades (1.2.3): an HDR10+ video that "Play HDR10+ videos as Dolby Vision", Always, sent as Dolby Vision to a display
    // that takes HDR10+: said as a note, with the setting as what to do (its own HDR10+ is the more faithful picture
    // there); nothing where Dolby Vision was chosen for the video (the page shows that choice), where it did not go out
    // as Dolby Vision, or for another video
    SummaryInput a;
    a.video = true;
    a.source = "hdr10plus";
    a.dvState = "native";
    a.signal = "dv";
    a.rateFit = "exact";
    const Summary plain = Decide(a);
    expect(plain.code == "ok" && plain.state == Severity::OK, "HDR10+ made Dolby Vision, nothing to say: OK, as before");
    a.hdr10PlusOver = "always";
    const std::vector<Note> notes = Notes(a);
    expect(notes.size() == 1 && notes[0].code == "hdr10plus_as_dv" && notes[0].arg == "always" &&
               notes[0].todo == "hdr10plusmode" && notes[0].severity == Severity::NOTE,
           "HDR10+ sent as Dolby Vision by Always to a display that takes HDR10+: said, with the setting");
    const Summary s = Decide(a);
    expect(s.state == Severity::NOTE && s.code == "hdr10plus_as_dv" && s.arg == "always" && s.todo == "hdr10plusmode",
           "... it is the sentence of the page, a note and not a warning");
    expect(s.head == plain.head, "... under the heading of what goes out, as before");
    a.dvState = "";
    expect(Notes(a).size() == 1, "... also where only the signal says Dolby Vision");
    a.signal = "hdr10plus";
    expect(Notes(a).empty(), "Always, but it did not go out as Dolby Vision: nothing said of it");
    a.signal = "dv";
    a.hdr10PlusOver = "choice";
    expect(Notes(a).empty(), "Dolby Vision chosen for the video, a display that takes HDR10+: nothing said");
    a.hdr10PlusOver = "";
    expect(Notes(a).empty(), "sent as Dolby Vision to a display without HDR10+: nothing said");
    a.hdr10PlusOver = "always";
    a.source = "hdr10";
    expect(Notes(a).empty(), "an HDR10 video: nothing said of HDR10+");
  }
  {
    // (2.0, issue #55) an HDR video on the HDMI port of an HD 630 with "HDR over HDMI on Intel graphics" off:
    // its connector has no HDR property, and the player information said "not known" of what the TV is told. The
    // TV is told SDR (hades.out.signal sdr), the heading says the video is not sent as HDR, and what to do names
    // that setting where the connector names its kernel option; any other case keeps the HDR settings as before
    SummaryInput h;
    h.video = true;
    h.source = "hdr10";
    h.signal = "sdr";
    h.rateFit = "exact";
    h.hdrNotSent = "noprop";
    h.hdrGmpOffered = true;
    Summary s = Decide(h);
    expect(s.state == Severity::WARN && s.code == "hdr_not_sent" && s.arg == "noprop" && s.todo == "hdrgmp",
           "no HDR property, the Intel option offered: turning it on is what to do (" + s.code + " " + s.todo + ")");
    expect(HeadCode(h) == "hdr_lost", "... and the heading says the TV is not told it is HDR (" + HeadCode(h) + ")");
    h.hdrGmpOffered = false;
    s = Decide(h);
    expect(s.code == "hdr_not_sent" && s.todo == "hdr",
           "no HDR property and no such option: the HDR settings, as before (" + s.todo + ")");
    h.hdrGmpOffered = true;
    h.hdrNotSent = "nostatic";
    s = Decide(h);
    expect(s.code == "hdr_not_sent" && s.todo == "hdr",
           "another reason with the option offered: the HDR settings, as before (" + s.todo + ")");
    // an SDR video there: SDR, nothing to do; and no note that the output is not known
    SummaryInput p;
    p.video = true;
    p.source = "sdr";
    p.signal = "sdr";
    p.rateFit = "exact";
    p.hdrGmpOffered = true;
    s = Decide(p);
    expect(HeadCode(p) == "sdr" && s.state == Severity::OK && Notes(p).empty(),
           "an SDR video on that port: SDR, with nothing to say (" + HeadCode(p) + ")");
  }
  // (3.1) a picture without the residual of its enhancement layer: for a moment, or for the whole of a file that was
  // converted without the layer. Neither is a fault, and there is nothing to be done
  {
    SummaryInput f;
    f.video = true;
    f.source = "dolbyvision";
    f.signal = "dv";
    f.rateFit = "exact";
    f.felGap = true;
    Summary s = Decide(f);
    expect(Notes(f).size() == 1 && s.state == Severity::NOTE && s.code == "fel_resync" && s.todo.empty(),
           "a frame that waits for its layer (" + s.code + ")");
    f.felGone = true;
    s = Decide(f);
    expect(Notes(f).size() == 1 && s.state == Severity::NOTE && s.code == "fel_gone" && s.todo.empty(),
           "a file without the layer that its metadata ask for (" + s.code + ")");
    f.felGap = false;
    s = Decide(f);
    expect(s.state == Severity::OK && s.code != "fel_gone", "a file of one layer that asks for none: nothing (" + s.code + ")");
  }
  // the badge of Dolby Vision: with the second number of the profile where it says what the base layer is
  {
    const auto badge = [](int profile, int compat, const char* layers = "BL")
    { return VideoBadge("dolbyvision", false, profile, compat, layers); };
    const std::string dv = "Dolby Vision, ";
    expect(badge(20, 0) == dv + "P20.0" && badge(20, 4) == dv + "P20.4",
           "a 3D film says 20.0 or 20.4 (" + badge(20, 0) + "; " + badge(20, 4) + ")");
    expect(badge(10, 0) == dv + "P10.0" && badge(10, 1) == dv + "P10.1" && badge(8, 4) == dv + "P8.4",
           "as AV1 and profile 8 do (" + badge(10, 1) + ")");
    expect(badge(5, 0) == dv + "P5" && badge(8, 0) == dv + "P8" && badge(7, 6, "FEL") == dv + "FEL" &&
               badge(0, 0) == "Dolby Vision",
           "and the others as before (" + badge(5, 0) + ")");
  }
  expect(CLostFrames::MIN_LOST == 6 && CLostFrames::WINDOW_S == 30.0 && CLostFrames::PART_S == 10.0 &&
             CLostFrames::SETTLE_S == 5.0 && LOST_GPU_BUSY == 90,
         "the thresholds: 6 frames over 30 s in two parts of 10 s, 5 s left out after a change, the graphics busy from 90 %");
  if (failed)
    std::printf("FAILED (%d)\n", failed);
  else
    std::printf("PASSED\n");
  return failed ? 1 : 0;
}
