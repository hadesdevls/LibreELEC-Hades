/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Host test of what the output sends now, as its driver says it (windowing/gbm/OutputSaid.h), on a debugfs made in the
 * folder of the first argument:
 *  1. the line of hades_output as the kernel writes it (tools/regress/linux/output_line_test.c), and what is not known
 *     in it left as not said; the file read, with the bits alone of an older kernel where it is not there;
 *  2. NV_OUTPUT_LINK and NV_OUTPUT_BPC of nvidia-drm, every value of each field, and a module that says the format alone;
 *  3. the words for the log and for the page;
 *  4. the difference from what was asked for: none for what agrees or is not said, each part by itself, and the signal
 *     with the colorimetry; told only once it has stayed for two seconds;
 *  5. the reader: it never reads on the thread that asks, never gives an output what another one sent, throws away a
 *     reading that a change of the output overtook, reads once for each output, and again only while the page is open; a
 *     task that ends after the reader is gone writes nothing freed (AddressSanitizer);
 *  6. the lines of the log around a video: one before it, one when it has settled, and one and five seconds after it;
 *  7. (3.1) the line of a change of signal, with what comes of it.
 * Built with -I <Kodi tree>/xbmc; each failure prints FAIL; the last line says PASSED or FAILED.
 */
#include "windowing/gbm/OutputSaid.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace KODI::WINDOWING::GBM;
using namespace std::chrono_literals;
namespace OS = OUTPUT_SAID;

namespace
{
int g_checks = 0;
int g_failures = 0;
void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}
void Is(const std::string& got, const std::string& want, const std::string& what)
{
  Check(got == want, what + ": \"" + got + "\", not \"" + want + "\"");
}
void Write(const std::string& file, const std::string& text)
{
  std::filesystem::create_directories(std::filesystem::path(file).parent_path());
  std::ofstream(file, std::ios::trunc) << text;
}
OS::Said Of(const std::string& line)
{
  return OS::Parse(line + "\n");
}
std::string Differs(const std::string& line, const OS::Asked& asked)
{
  const auto difference = OS::Compare(Of(line), asked, "BT.709");
  return difference ? difference->said + " | " + difference->asked + (difference->signal ? " | signal" : "") : "";
}

void Lines(const std::string& root)
{
  Is(OS::FileOf("i915", 0, 2), "/sys/kernel/debug/dri/0/crtc-2/hades_output", "the file of i915");
  Is(OS::FileOf("xe", 0, 1), "/sys/kernel/debug/dri/0/crtc-1/hades_output", "the file of xe");
  Is(OS::FileOf("amdgpu", 1, 0), "/sys/kernel/debug/dri/1/crtc-0/hades_output", "the file of amdgpu");
  for (const char* driver : {"nvidia-drm", "nouveau", "virtio_gpu", ""})
    Is(OS::FileOf(driver, 0, 0), "", std::string("no file of ") + driver);

  const OS::Said hdr =
      Of("format=ycbcr422 bpc=12 colorimetry=bt2020 range=limited signal=pq avi=ycbcr422/limited");
  Check(hdr.link.format == "ycbcr422" && hdr.link.bpc == 12 && hdr.colorimetry == "bt2020" && hdr.range == "limited" &&
            hdr.signal == "pq" && hdr.avi.empty() && hdr.Known(),
        "an HDR10 output");
  const OS::Said sdr = Of("format=rgb bpc=8 colorimetry=default range=full signal=sdr avi=rgb/default");
  Check(sdr.link.format == "rgb" && sdr.link.bpc == 8 && sdr.colorimetry == "default" && sdr.range == "full" &&
            sdr.signal == "sdr" && sdr.avi.empty(),
        "an SDR output");
  const OS::Said tunnel =
      Of("format=rgb bpc=8 colorimetry=bt2020 range=full signal=dv avi=ycbcr422/limited");
  Is(tunnel.avi, "ycbcr422/limited", "the tunnel: the display is told another format than the link has");
  Is(Of("format=rgb bpc=8 signal=sdr avi=none").avi, "", "no AVI InfoFrame is not another format");
  for (const char* signal : {"sdr", "hdrgamma", "pq", "hlg", "hdr10plus", "dv"})
    Is(Of("format=rgb bpc=8 signal=" + std::string(signal)).signal, signal, "a kind of signal");
  for (const char* format : {"rgb", "ycbcr444", "ycbcr422", "ycbcr420"})
    Is(Of("format=" + std::string(format) + " bpc=10").link.format, format, "a pixel format");
  // what is not known is not said
  Is(Of("format=rgb bpc=8 signal=unknown").signal, "", "a signal that the kernel does not know");
  Is(Of("format=rgb bpc=8 range=default").range, "", "a range that is none of the two");
  Check(!Of("format=unknown bpc=9").Known(), "a format and a depth that are none");
  for (const char* bpc : {"0", "9", "24", "8x", "-8", "", "99999999999"})
    Check(Of("format=rgb bpc=" + std::string(bpc)).link.bpc == 0, std::string("not a depth: ") + bpc);
  Is(Of("format=rgb bpc=8 colorimetry=<b>x").colorimetry, "", "a colorimetry that is no word");
  for (const char* line : {"", " ", "=", "format", "format=", "bpc", "rgb 8", "Current: 8"})
    Check(!Of(line).Known(), std::string("nothing said: \"") + line + "\"");
  Check(Of("later=1 format=rgb x bpc=10 signal=sdr more=2").link.Known(), "a field that comes later is no harm");
  Check(OS::Parse("format=rgb bpc=8\nformat=ycbcr444 bpc=10\n").link.format == "rgb", "the first line alone");

  // the file, and the one of an older kernel
  const std::string file = OS::FileOf("i915", 0, 0, root), bits = LINK_BPC::FileOf("i915", 0, 0, root);
  Check(!OS::Read(file, bits).Known(), "neither file is there");
  Write(bits, "Current: 10\n");
  const OS::Said old = OS::Read(file, bits);
  Check(old.link.bpc == 10 && old.link.format.empty() && old.signal.empty() && old.Known() && !old.link.Known(),
        "an older kernel: the bits alone");
  Write(file, "format=rgb bpc=8 colorimetry=default range=limited signal=sdr avi=rgb/limited\n");
  Check(OS::Read(file, bits).link.bpc == 8 && OS::Read(file, bits).range == "limited", "the file read, before that one");
}

void Nvidia()
{
  const auto value = [](uint64_t kind, uint64_t format, uint64_t colorimetry, uint64_t limited, uint64_t signal)
  { return kind | format << 16 | colorimetry << 24 | limited << 27 | signal << 28; };
  const char* const formats[] = {"rgb", "ycbcr444", "ycbcr422", "ycbcr420"};
  for (uint64_t format = 0; format < 4; ++format)
    Is(OS::OfNvidia(value(2, format, 1, 0, 1), 8).link.format, formats[format], "NVIDIA: a pixel format");
  const char* const colorimetries[] = {"", "default", "bt601", "bt709", "bt2020", "", "", ""};
  for (uint64_t colorimetry = 0; colorimetry < 8; ++colorimetry)
    Is(OS::OfNvidia(value(3, 0, colorimetry, 0, 1), 10).colorimetry, colorimetries[colorimetry],
       "NVIDIA: a colorimetry");
  const char* const signals[] = {"", "sdr", "hdrgamma", "pq", "hlg", "hdr10plus", "dv", ""};
  for (uint64_t signal = 0; signal < 8; ++signal)
    Is(OS::OfNvidia(value(4, 0, 1, 0, signal), 10).signal, signals[signal], "NVIDIA: a kind of signal");
  Is(OS::OfNvidia(value(1, 0, 1, 1, 1), 8).range, "limited", "NVIDIA: limited range");
  Is(OS::OfNvidia(value(1, 0, 1, 0, 1), 8).range, "full", "NVIDIA: full range");
  // an FRL rate between them, and the module before that says the link and the format alone
  const OS::Said before = OS::OfNvidia(3 | 6 << 8 | 0 << 16, 10);
  Check(before.link.format == "rgb" && before.link.bpc == 10 && before.colorimetry.empty() && before.range.empty() &&
            before.signal.empty(),
        "NVIDIA: a module that says the format alone says nothing of the rest");
  Check(!OS::OfNvidia(std::nullopt, 8).Known() && !OS::OfNvidia(0, 8).Known(), "NVIDIA: no link said");
  Check(OS::OfNvidia(value(1, 0, 1, 0, 1), std::nullopt).link.bpc == 0 &&
            OS::OfNvidia(value(1, 0, 1, 0, 1), 9).link.bpc == 0 &&
            OS::OfNvidia(value(1, 0, 1, 0, 1), 0x100000008).link.bpc == 0,
        "NVIDIA: a depth that is none");
}

void Words()
{
  Is(OS::LogText(Of("format=ycbcr422 bpc=12 colorimetry=bt2020 range=limited signal=pq avi=ycbcr422/limited")),
     "ycbcr422, 12 bits, bt2020, limited range, pq", "the log");
  Is(OS::LogText(Of("format=rgb bpc=8 colorimetry=default range=full signal=dv avi=ycbcr422/limited")),
     "rgb, 8 bits, default colorimetry, full range, dv (the display is told ycbcr422/limited)", "the log of the tunnel");
  Is(OS::LogText(Of("bpc=10")), "10 bits", "the log of an older kernel");
  Is(OS::PixelFormat(Of("format=rgb")), "rgb", "the code of RGB");
  Is(OS::PixelFormat(Of("format=ycbcr422")), "422", "the code of 4:2:2");
  Is(OS::PixelFormat({}), "", "no code of nothing");
  Is(OS::ColorimetryName("default", "BT.601"), "BT.601", "a colorimetry that is left to the mode");
  Is(OS::ColorimetryName("bt2020", "BT.709"), "BT.2020", "BT.2020");
  Is(OS::ColorimetryName("p3-d65", "BT.709"), "P3-D65", "P3-D65");
  Is(OS::ColorimetryName("xvycc709", "BT.709"), "xvycc709", "one without a name here");
}

void Differences()
{
  const std::string hdr = "format=ycbcr422 bpc=12 colorimetry=bt2020 range=limited signal=pq";
  const std::string sdr = "format=rgb bpc=8 colorimetry=default range=full signal=sdr";
  Is(Differs(hdr, {"pq", "BT2020_YCC", {"ycbcr422", 12}}), "", "HDR10 as asked");
  Is(Differs(hdr, {"pq", "BT2020_RGB", {}}), "", "which of the two BT.2020 was asked for is no difference");
  Is(Differs(sdr, {"sdr", "Default", {}}), "", "SDR as asked");
  Is(Differs("format=ycbcr444 bpc=8 colorimetry=bt709 range=limited signal=sdr", {"sdr", "Default", {}}), "",
     "BT.709 that the driver names by itself");
  Is(Differs(sdr, {"", "", {}}), "", "nothing asked");
  Is(Differs("bpc=8", {"pq", "BT2020_RGB", {"ycbcr422", 12}}), "", "an older kernel that says the bits alone");
  Is(Differs(sdr, {"sdr", "Something", {}}), "", "a value of the property that is not known here");
  Is(Differs(sdr, {"pq", "Default", {}}), "SDR | HDR10 | signal", "HDR10 that is not sent");
  Is(Differs(hdr, {"sdr", "BT2020_RGB", {}}), "HDR10 | SDR | signal", "HDR10 that stays");
  Is(Differs("format=rgb bpc=8 colorimetry=default range=full signal=sdr", {"dv", "", {}}), "SDR | Dolby Vision | signal",
     "Dolby Vision that is not sent");
  Is(Differs(hdr, {"hdr10plus", "", {}}), "HDR10 | HDR10+ | signal", "HDR10+ without its metadata");
  Is(Differs("format=ycbcr422 bpc=12 colorimetry=default range=limited signal=pq", {"pq", "BT2020_YCC", {}}),
     "BT.709 | BT.2020", "a colorimetry that the display is not told");
  Is(Differs("format=rgb bpc=8 colorimetry=bt2020c range=full signal=sdr", {"sdr", "Default", {}}),
     "BT.2020 CL | BT.709", "a colorimetry that nobody asked for");
  Is(Differs("format=rgb bpc=8 colorimetry=p3-d65 range=full signal=sdr", {"sdr", "DCI-P3_RGB_D65", {}}), "", "P3 as asked");
  Is(Differs("format=rgb bpc=8 colorimetry=p3-d65 range=full signal=sdr", {"sdr", "BT2020_RGB", {}}), "P3-D65 | BT.2020",
     "P3 in place of BT.2020");
  Is(Differs("format=rgb bpc=8 colorimetry=bt2020 range=full signal=pq", {"pq", "BT2020_RGB", {"ycbcr422", 12}}),
     "8 bits, RGB | 12 bits, YCbCr 4:2:2", "another format and depth than the driver answered");
  Is(Differs("format=ycbcr422 bpc=10 colorimetry=bt2020 range=limited signal=pq", {"pq", "BT2020_RGB", {"ycbcr422", 12}}),
     "10 bits, YCbCr 4:2:2 | 12 bits, YCbCr 4:2:2", "the depth alone");
  Is(Differs(sdr, {"pq", "BT2020_RGB", {"ycbcr422", 12}}),
     "SDR, BT.709 | HDR10, BT.2020 | signal", "all of it: the signal and the colorimetry");

  OS::CHold hold;
  const std::chrono::steady_clock::time_point t{100s};
  Check(!hold.Holds("a", t) && !hold.Holds("a", t + 1999ms) && hold.Holds("a", t + 2s) && hold.Holds("a", t + 9s),
        "a difference is told once it has stayed for two seconds");
  Check(!hold.Holds("b", t + 9500ms) && !hold.Holds("", t + 10s) && !hold.Holds("b", t + 11500ms) &&
            hold.Holds("b", t + 13500ms),
        "... another one, or one that went and came back, begins again");
  Check(!hold.Holds("", t + 20s) && !hold.Holds("", t + 30s), "nothing is never told");
}

void Reader(const std::string& root)
{
  const std::string file = OS::FileOf("i915", 0, 1, root);
  const auto rgb = [](unsigned int bpc) { return "format=rgb bpc=" + std::to_string(bpc) + " signal=sdr\n"; };
  Write(file, rgb(8));
  int prepared = 0;
  const std::function<OS::CReader::Task()> read = [&prepared, file]
  {
    ++prepared;
    return OS::CReader::Task([file] { return OS::Read(file, ""); });
  };
  std::vector<std::function<void()>> tasks;
  auto reader =
      std::make_unique<OS::CReader>([&tasks](std::function<void()> task) { tasks.push_back(std::move(task)); });
  const auto of = [&](const char* output, bool again) { return reader->Of(output, read, again).link.bpc; };
  const auto run = [&tasks]
  {
    std::vector<std::function<void()>> now;
    now.swap(tasks);
    for (const auto& task : now)
      task();
  };
  Check(of("menus", false) == 0 && tasks.size() == 1, "nothing is known at first, and it is asked elsewhere");
  Check(of("menus", true) == 0 && tasks.size() == 1 && prepared == 1, "one task at a time");
  run();
  Check(of("menus", false) == 8 && tasks.empty(), "known, and not read again with the page closed");
  Check(prepared == 1, "... nor anything made ready for a reading that is not to be");
  Write(file, rgb(12));
  Check(of("menus", true) == 8 && tasks.size() == 1, "read again with the page open, the last one meanwhile");
  run();
  Check(of("menus", false) == 12, "... and the new one is given");
  Check(of("film", false) == 0 && tasks.size() == 1, "another output: what the one before sent is not its own");
  // the output changes again before the task runs: what it reads may be of either
  Check(of("menus", false) == 0 && tasks.size() == 1, "back to the first one while the task waits");
  run();
  Check(of("menus", false) == 0 && tasks.size() == 1, "a reading that a change overtook is thrown away");
  run();
  Check(of("menus", false) == 12, "... and the one after it is taken");
  // a file that cannot be read (a kernel that is locked down): asked once, not known
  std::filesystem::remove(file);
  Check(of("locked", false) == 0 && tasks.size() == 1, "a file that went");
  run();
  Check(of("locked", false) == 0 && tasks.empty(), "not known, and not asked for ever");
  // a driver that says nothing
  int asked = 0;
  const std::function<OS::CReader::Task()> none = [&asked]
  {
    ++asked;
    return OS::CReader::Task();
  };
  Check(!reader->Of("none", none, false).Known() && !reader->Of("none", none, false).Known() && tasks.empty() && asked == 1,
        "a driver that says nothing: nothing is read, and it is asked once");
  // the reader goes while its task waits
  Write(file, rgb(10));
  Check(of("end", false) == 0 && tasks.size() == 1, "the last question");
  reader.reset();
  run();
}

void Around()
{
  using enum OS::Moment;
  const std::chrono::steady_clock::time_point t{100s};
  // Twice a second, from a second in the menus: video 7 from second 1 to 4 (settled at 2.5), the menus to 10, video 8
  // from 10 to 12 (never settled), 9 right after it to 14 (settled at once), and the menus for good
  OS::CMoments moments;
  std::string told;
  for (int tick = 0; tick <= 50; ++tick)
  {
    const double s = tick * 0.5;
    const auto video = s < 1    ? std::nullopt
                       : s < 4  ? std::optional<unsigned int>(7)
                       : s < 10 ? std::nullopt
                       : s < 12 ? std::optional<unsigned int>(8)
                       : s < 14 ? std::optional<unsigned int>(9)
                                : std::nullopt;
    const bool settled = (s >= 2.5 && s < 4) || (s >= 12 && s < 14);
    const auto moment = moments.Look(video, settled, t + tick * 500ms);
    if (moment != NONE)
    {
      const char* const names[] = {"", "before", "start", "1s", "5s"};
      char line[64];
      std::snprintf(line, sizeof(line), "%s%s %u at %.1f", told.empty() ? "" : ", ", names[static_cast<int>(moment)],
                    moments.Video(), s);
      told += line;
    }
  }
  Is(told,
     "before 7 at 1.0, start 7 at 2.5, 1s 7 at 5.0, 5s 7 at 9.0, before 8 at 10.0, start 9 at 12.5, 1s 9 at 15.0, "
     "5s 9 at 19.0",
     "the moments");
  // a video that begins less than five seconds after the one before
  OS::CMoments soon;
  Check(soon.Look(1, false, t) == BEFORE && soon.Look(1, true, t + 1s) == START &&
            soon.Look(std::nullopt, false, t + 2s) == NONE && soon.Look(std::nullopt, false, t + 3s) == AFTER_1S &&
            soon.Look(2, false, t + 4s) == BEFORE && soon.Look(2, false, t + 8s) == NONE &&
            soon.Look(2, true, t + 9s) == START,
        "a video that begins soon after: nothing more is said of the one before");

  const OS::Said sdr = Of("format=rgb bpc=8 colorimetry=default range=full signal=sdr avi=rgb/default");
  const OS::Said hdr = Of("format=ycbcr422 bpc=12 colorimetry=bt2020 range=limited signal=pq avi=ycbcr422/limited");
  Is(OS::LineOf(BEFORE, 3, sdr, "", true).text,
     "Output before video 3: rgb, 8 bits, default colorimetry, full range, sdr", "the line before");
  Is(OS::LineOf(START, 3, hdr, "pq", true).text,
     "Output at the start of video 3: ycbcr422, 12 bits, bt2020, limited range, pq; Kodi asks for pq", "... at the start");
  const auto one = OS::LineOf(AFTER_1S, 3, hdr, "sdr", true);
  Check(one.text.starts_with("Output 1 s after video 3: ycbcr422") && !one.warning,
        "... after a second, when it may still be on its way");
  const auto stayed = OS::LineOf(AFTER_5S, 3, hdr, "sdr", true);
  Is(stayed.text,
     "Output 5 s after video 3: still HDR10 with the menus in SDR: ycbcr422, 12 bits, bt2020, limited range, pq; Kodi "
     "asks for sdr",
     "... after five, still in HDR");
  Check(stayed.warning, "... which is a warning");
  Check(!OS::LineOf(AFTER_5S, 3, hdr, "pq", false).warning && !OS::LineOf(AFTER_5S, 3, sdr, "sdr", true).warning &&
            !OS::LineOf(AFTER_5S, 3, Of("bpc=8"), "sdr", true).warning,
        "... not with the menus in HDR, not for SDR, not where the signal is not said");
  Is(OS::LineOf(AFTER_5S, 3, {}, "sdr", true).text, "", "nothing is said of an output that says nothing");
  Is(OS::LineOf(NONE, 3, sdr, "sdr", true).text, "", "... nor at no moment");
}

void Signals()
{
  const OS::Said sdr = Of("format=rgb bpc=8 colorimetry=default range=full signal=sdr avi=rgb/default");
  const OS::Said hdr = Of("format=ycbcr422 bpc=12 colorimetry=bt2020 range=limited signal=pq avi=ycbcr422/limited");
  OS::Signal signal{"3840x2160 at 23.976 Hz", hdr, "pq", "LG TV SSCR2", true};
  const std::string text = "Signal: 3840x2160 at 23.976 Hz, ycbcr422, 12 bits, bt2020, limited range, pq; asked for ";
  auto line = OS::SignalLine(signal);
  Is(line.text, text + "HDR10; LG TV SSCR2; sound output open. As it was asked for", "a change of signal");
  Check(!line.warning, "... is no warning");
  signal.asked = "dv";
  line = OS::SignalLine(signal);
  Is(line.text,
     text + "Dolby Vision; LG TV SSCR2; sound output open. Not what was asked for: HDR10 goes out, not Dolby Vision",
     "another one than was asked for");
  Check(line.warning, "... is a warning");
  signal.sound = false;
  Check(OS::SignalLine(signal).text.ends_with("Not what was asked for: HDR10 goes out, not Dolby Vision"),
        "the signal is told before the sound");
  signal.asked = "pq";
  line = OS::SignalLine(signal);
  Is(line.text, text + "HDR10; LG TV SSCR2; sound output closed. The sound did not come back with the picture", "without sound");
  Check(line.warning, "... is a warning");
  signal.asked = "dv";
  signal.display.reset();
  line = OS::SignalLine(signal);
  Is(line.text,
     text + "Dolby Vision; no EDID; sound output closed. The display cannot be asked what it takes: a cable, an adaptor, or "
            "a receiver that is off",
     "without an EDID that is told, and not what follows from it");
  Check(line.warning, "... is a warning");
  Is(OS::SignalLine({"1920x1080 at 60.000 Hz", Of("bpc=8"), "sdr", "", true}).text,
     "Signal: 1920x1080 at 60.000 Hz, 8 bits; asked for SDR; a display without a name; sound output open. The driver does "
     "not say which kind of signal it is",
     "a driver that says the bits alone");
  Is(OS::SignalLine({"1920x1080 at 60.000 Hz", {}, "sdr", "A", true}).text, "", "a driver that says nothing");
  Is(OS::SignalLine({"1920x1080 at 60.000 Hz", sdr, "", "A", true}).text,
     "Signal: 1920x1080 at 60.000 Hz, rgb, 8 bits, default colorimetry, full range, sdr; A; sound output open. As it was "
     "asked for",
     "what was asked for is not known");
}
} // namespace

int main(int argc, char** argv)
{
  const std::string root = std::string(argc > 1 ? argv[1] : ".") + "/debug";
  Lines(root);
  Nvidia();
  Words();
  Differences();
  Reader(root);
  Around();
  Signals();
  std::printf("OUTPUTSAID-TEST %s: %d checks, %d failed\n", g_failures ? "FAILED" : "PASSED", g_checks, g_failures);
  return g_failures ? 1 : 0;
}
