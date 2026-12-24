/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * A file of subtitles that a phone sends is read by Kodi's own readers, on the thread that plays the film: one that is
 * wrong may show nothing, and the film goes on. Kodi's factory and readers as they are, without libass: what they would
 * hand to it is kept here. Usage: subtitles_test <rounds> [<seed>]. "FAIL: ..." for what does not hold. */

#include "changed.h"
#include "subtitles_stand_ins.h"

#include "DVDSubtitles/DVDFactorySubtitle.h"
#include "DVDSubtitles/DVDSubtitleParserSSA.h"
#include "DVDSubtitles/DVDSubtitleStream.h"
#include "DVDSubtitles/SubtitlesAdapter.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <optional>

namespace
{
struct Line
{
  std::string text;
  double start, stop;
};
std::vector<Line> g_lines;
std::string g_file;
int g_checks = 0, g_failed = 0;

void Check(bool good, const std::string& what)
{
  ++g_checks;
  if (!good)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}
} // namespace

// ---------------------------------------------------------------- the rest of Kodi

bool CCharsetConverter::utf8ToW(const std::string& in, std::wstring& out, bool, bool, bool)
{
  out.clear();
  for (size_t i = 0; i < in.size();)
  {
    const auto c = static_cast<unsigned char>(in[i]);
    const size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
    if (!n || i + n > in.size())
      return false;
    wchar_t w = n == 1 ? c : c & (0x7F >> n);
    for (size_t k = 1; k < n; ++k)
      w = w << 6 | (static_cast<unsigned char>(in[i + k]) & 0x3F);
    out += w;
    i += n;
  }
  return true;
}
bool CCharsetConverter::wToUTF8(const std::wstring& in, std::string& out, bool)
{
  out.clear();
  for (const wchar_t w : in)
  {
    const auto c = static_cast<uint32_t>(w);
    if (c > 0x10FFFF)
    {
      out.clear();
      return false;
    }
    if (c < 0x80)
      out += static_cast<char>(c);
    else if (c < 0x800)
      out.append({static_cast<char>(0xC0 | c >> 6), static_cast<char>(0x80 | (c & 63))});
    else if (c < 0x10000)
      out.append({static_cast<char>(0xE0 | c >> 12), static_cast<char>(0x80 | (c >> 6 & 63)), static_cast<char>(0x80 | (c & 63))});
    else
      out.append({static_cast<char>(0xF0 | c >> 18), static_cast<char>(0x80 | (c >> 12 & 63)), static_cast<char>(0x80 | (c >> 6 & 63)),
                  static_cast<char>(0x80 | (c & 63))});
  }
  return true;
}

CDVDSubtitleStream::CDVDSubtitleStream() = default;
CDVDSubtitleStream::~CDVDSubtitleStream() = default;
bool CDVDSubtitleStream::Open(const std::string&)
{
  m_subtitleData = g_file;
  m_arrayParser.Reset(m_subtitleData.c_str(), static_cast<int>(m_subtitleData.size()));
  return !m_subtitleData.empty();
}
std::string CDVDSubtitleStream::Read(int length) { return m_arrayParser.ReadNextString(length); }
bool CDVDSubtitleStream::Seek(int offset) { return m_arrayParser.SetPosition(offset); }
bool CDVDSubtitleStream::ReadLine(std::string& line) { return m_arrayParser.ReadNextLine(line); }

CSubtitlesAdapter::CSubtitlesAdapter() = default;
CSubtitlesAdapter::~CSubtitlesAdapter() = default;
bool CSubtitlesAdapter::Initialize() { return true; }
int CSubtitlesAdapter::AddSubtitle(std::string& text, double start, double stop) { return AddSubtitle(text, start, stop, nullptr); }
int CSubtitlesAdapter::AddSubtitle(std::string& text, double start, double stop, KODI::SUBTITLES::STYLE::subtitleOpts*)
{
  if (text.c_str()[0] == '\0')
    return NO_SUBTITLE_ID;
  g_lines.push_back({text, start, stop});
  return static_cast<int>(g_lines.size()) - 1;
}
void CSubtitlesAdapter::AppendToSubtitle(int id, const char* text)
{
  if (id != NO_SUBTITLE_ID)
    g_lines.at(static_cast<size_t>(id)).text += text;
}
void CSubtitlesAdapter::ChangeSubtitleStopTime(int id, double stop)
{
  if (id != NO_SUBTITLE_ID)
    g_lines.at(static_cast<size_t>(id)).stop = stop;
}
std::shared_ptr<CDVDOverlay> CSubtitlesAdapter::CreateOverlay() { return std::make_shared<CDVDOverlay>(); }
CDVDSubtitleParserSSA::CDVDSubtitleParserSSA(std::unique_ptr<CDVDSubtitleStream>&& stream, const std::string& file)
  : CDVDSubtitleParserText(std::move(stream), file, "SSA")
{
}
bool CDVDSubtitleParserSSA::Open(CDVDStreamInfo&) { return CDVDSubtitleParserText::Open(); }

namespace
{
struct Got
{
  bool read{false};
  std::string kind, threw;
  double seconds{0};
};

//! As CVideoPlayerSubtitle::OpenStream() does. Nothing there catches an exception: the thread of the player ends with it
Got Read(const std::string& file)
{
  g_file = file;
  g_lines.clear();
  Got got;
  const auto began = std::chrono::steady_clock::now();
  try
  {
    std::string name = "/run/hades-web/A film 1.srt";
    if (const std::unique_ptr<CDVDSubtitleParser> parser{CDVDFactorySubtitle::CreateParser(name)})
    {
      CDVDStreamInfo hints;
      got.kind = parser->GetName();
      got.read = parser->Open(hints);
    }
  }
  catch (const std::exception& e)
  {
    got.threw = e.what();
  }
  got.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
  return got;
}

const std::string VTT = "WEBVTT\nX-TIMESTAMP-MAP=LOCAL:00:00:00.000,MPEGTS:90000\n\nSTYLE\n::cue(.sign), ::cue(b) {\n  color: rgb(1,2,3);\n"
                        "  font-style: italic;\n}\n::cue(#one) { color: orange; font-weight: bold }\n\nNOTE nothing\n\none\n"
                        "00:00:01.000 --> 00:00:02.500 position:10%,line-left align:start size:50% line:20%\n<c.sign>Hello</c> <b>all</b>\nof you\n\n"
                        "01:02:03.004 --> 01:02:05.006 line:-1 vertical:rl\n<v Ann>Two <01:02:04.004>words &amp; more\n";
const std::string SRT = "1\n00:00:01,000 --> 00:00:02,500\n<i>Hello</i> <font color=\"#112233\">all</font>\nof&nbsp;you &#8212; &#x41;\n\n"
                        "2\n00:00:03,000 --> 00:00:04,000\n<b>Two\n";
const std::string SAMI = "<SAMI>\n<HEAD>\n<STYLE TYPE=\"text/css\">\n.ENCC {Name:English; lang:en-US; SAMIType:CC;}\n"
                         ".ESCC {Name:Spanish; lang:es-ES; SAMIType:CC;}\n</STYLE>\n</HEAD>\n<BODY>\n"
                         "<SYNC START=1000><P Class=ENCC>Hello<br>all</P><P Class=ESCC>Hola</P>\n<SYNC START=2000><P Class=ENCC>&nbsp;\n</BODY>\n";
const std::string MICRO = "{25}{50}{Y:b}Hello|{y:i}all{c:$0000ff}\n{75}{100}/Two\n";
const std::string MPL2 = "[10][25]/Hello|all\n[30][40]Two\n";
const std::string VPLAYER = "00:00:01:Hello|all\n00:00:03:Two\n";

//! ... with the good line after it
std::string Vtt(const std::string& before, const std::string& cue)
{
  return "WEBVTT\n" + before + "\n\n" + cue + "\nwrong\n\n00:00:07.000 --> 00:00:08.000\ngood\n";
}
void GoesOn(const std::string& what, const std::string& file)
{
  const Got got = Read(file);
  Check(got.threw.empty(), what + ": the player would end: " + got.threw);
  Check(std::ranges::any_of(g_lines, [](const Line& line) { return line.text.find("good") != line.text.npos; }),
        what + ": what comes after it is not read");
  for (const Line& line : g_lines)
    Check(std::isfinite(line.start) && std::isfinite(line.stop), what + ": a time that is none");
}

void Said(const std::string& what, const std::string& file, const std::string& kind, const std::vector<Line>& lines)
{
  const Got got = Read(file);
  Check(got.read && got.threw.empty() && got.kind.starts_with(kind), what + ": it is not read: " + got.kind + got.threw);
  Check(g_lines.size() == lines.size(), what + ": " + std::to_string(g_lines.size()) + " lines");
  for (size_t i = 0; i < std::min(lines.size(), g_lines.size()); ++i)
    Check(g_lines[i].text == lines[i].text && g_lines[i].start == lines[i].start && g_lines[i].stop == lines[i].stop,
          what + ": \"" + g_lines[i].text + "\" from " + std::to_string(g_lines[i].start) + " to " + std::to_string(g_lines[i].stop));
}
} // namespace

int main(int argc, char** argv)
{
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  const long rounds = argc > 1 ? std::atol(argv[1]) : 2000;
  const uint64_t seed = argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 1;
  const char* last = argc > 3 ? argv[3] : nullptr;

  // ---- the ones that people have
  Said("WebVTT", VTT, "WebVTT",
       {{"{\\an7}{\\b1}{\\c&H  a5ff&}{\\i1}{\\c}{\\c&H 30201&}Hello{\\i0}{\\c}{\\c&H  a5ff&} all\nof you{\\b0}{\\c}", 2e6, 3.5e6},
        {"{\\an2}Two {\\k100}words & more", 3724.004e6, 3726.006e6}});
  Said("SubRip", SRT, "SubRip",
       {{"{\\i1}Hello{\\i0} {\\c&H332211&}all{\\c}\nof\xC2\xA0you \xE2\x80\x94 A", 1e6, 2.5e6}, {"{\\b1}Two{\\b0}", 3e6, 4e6}});
  Said("MPL2", MPL2, "MPL2", {{"{\\i1}Hello{\\i0}\nall", 1e6, 2.5e6}, {"Two", 3e6, 4e6}});
  Said("VPlayer", VPLAYER, "VPlayer", {{"Hello\nall", 1e6, 3e6}, {"Two", 3e6, 7e6}});
  Check(Read(MICRO).read && g_lines.size() == 2, "MicroDVD: it is not read");
  Check(Read(SAMI).read && !g_lines.empty() && g_lines[0].text.starts_with("Hello\nall"), "SAMI: it is not read");

  // ---- numbers that do not fit
  const std::string nines(400, '9');
  const std::string hours = nines.substr(0, 12);
  GoesOn("hours without end", Vtt("", hours + ":00:00.000 --> " + hours + ":00:01.000"));
  GoesOn("hours that are no number at all", Vtt("", nines + ":00:00.000 --> " + nines + ":00:01.000"));
  GoesOn("hours in the middle of the text", Vtt("", "00:00:01.000 --> 00:00:02.000\n<" + hours + ":00:00.000>one"));
  GoesOn("a clock of a stream without end", Vtt("X-TIMESTAMP-MAP=LOCAL:00:00:00.000,MPEGTS:" + nines, "00:00:01.000 --> 00:00:02.000"));
  GoesOn("... that begins at such an hour", Vtt("X-TIMESTAMP-MAP=LOCAL:" + hours + ":00:00.000,MPEGTS:1", "00:00:01.000 --> 00:00:02.000"));
  for (const char* what : {"position:", "size:", "line:", "line:-"})
    GoesOn(std::string("a ") + what + " without end", Vtt("", "00:00:01.000 --> 00:00:02.000 " + (what + nines) + "%"));
  GoesOn("SubRip, hours without end", nines + ":00:00,000 --> " + nines + ":00:01,000\nwrong\n\n00:00:07,000 --> 00:00:08,000\ngood\n");
  GoesOn("MicroDVD, pictures without end", "{" + nines + "}{" + nines + "}wrong\n{1}{2}good\n");

  // ---- long ones: the picture waits for them (up to the 2 MB that a phone may send, or to the first that is too slow)
  double slowest = 0;
  for (const auto& [what, one] : std::vector<std::pair<std::string, std::string>>{
           {"tags", "<i>"}, {"tags of a colour", "<font color=red>"}, {"tags that nobody knows", "<x>"}, {"entities", "&amp;"},
           {"entities by number", "&#65;"}, {"openings", "<"}, {"letters", "a"}, {"spaces", " "}})
    for (const std::string& head : {std::string("1\n00:00:01,000 --> 00:00:02,000\nx"), std::string("WEBVTT\n\n00:00:01.000 --> 00:00:02.000\nx")})
      for (const size_t size : {64u << 10, 256u << 10, 1u << 20, 2u << 20})
      {
        std::string file = head;
        while (file.size() < size - 64)
          file += one;
        const Got got = Read(file + "\n\n");
        slowest = std::max(slowest, got.seconds);
        const bool good = got.threw.empty() && got.seconds < 5;
        Check(good, std::to_string(size >> 10) + " KB of " + what + ", " + got.kind + ": " + std::to_string(got.seconds) + " s" + got.threw);
        if (!good)
          break;
      }
  std::printf("the slowest of the long ones: %.1f s\n", slowest);

  // ---- and those that nobody wrote
  CChanged changed(seed, {VTT, SRT, SAMI, MICRO, MPL2, VPLAYER},
                   {"\n", "\r\n", "\r", "\r\r\n", "\n\n", " --> ", "00:00:01.000 --> 00:00:02.000\n", "<b>", "</b>", "<i>", "</i>", "<u>", "</u>",
                    "<c.sign>", "</c>", "<c.red>", "<v Ann>", "</v>", "<lang en>", "<00:00:01.500>", "&lrm;", "&#", "&#x", ";", "{", "}", "\\",
                    "\\26 ", "::cue", "::cue(", "::cue(#one)", "::cue(\\) {", "::cue(v[voice=\"Ann\"]) {", "STYLE\n", "NOTE\n", "REGION\n",
                    "color: rgb(255,255,255);", "color: red;", "font-weight: bold;", "X-TIMESTAMP-MAP=LOCAL:00:00:00.000,MPEGTS:1\n",
                    "position:50%", "position:1.5%,center", "size:50%", "line:0", "align:end", "\xEF\xBB\xBF", "\xC3", "\xF0\x9F\x98\x80",
                    "<font color=\"", "<P Class=ENCC>", "</P>", "<SYNC START=3000>", "{Y:b}", "{c:$ff0000}", "|", "/", "ScriptType: v4.00+\n"},
                   64 * 1024);
  long read = 0, lines = 0, threw = 0;
  for (long i = 0; i < rounds; ++i)
  {
    const std::string file = changed.Next();
    if (last)
      std::ofstream(last, std::ios::binary | std::ios::trunc) << file;
    const Got got = Read(file);
    read += got.read;
    lines += static_cast<long>(g_lines.size());
    slowest = std::max(slowest, got.seconds);
    if (!got.threw.empty() && threw++ < 3)
      Check(false, "file " + std::to_string(i) + " of " + std::to_string(seed) + ": the player would end: " + got.threw);
    if (got.seconds > 5)
      Check(false, "file " + std::to_string(i) + " of " + std::to_string(seed) + ": " + std::to_string(got.seconds) + " s");
  }
  Check(rounds < 100 || (read > rounds / 4 && lines > read), "they did not get far enough to say anything");
  std::printf("%ld files, %ld read, %ld lines; the slowest %.1f s\n", rounds, read, lines, slowest);
  std::printf("%s: %d failed of %d checks\n", g_failed ? "FAILED" : "PASSED", g_failed, g_checks);
  return g_failed ? 1 : 0;
}
