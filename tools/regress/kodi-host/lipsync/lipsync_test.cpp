// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// lipsync_test.cpp: xbmc/utils/LipSync.h of the Kodi tree: the video latency that a display declares in its EDID
// (the HDMI Vendor-Specific Data Block of a CTA-861 extension, HDMI 1.4b 8.3.2), read from EDIDs written here byte by
// byte and from real ones (arguments <file>=<progressive video ms>[,<interlaced video ms>], -1 for none), and the
// choice of "Lip sync with the sound on another output": how much the sound is delayed, and when nothing is.
// Prints a line per failed check and ALL PASSED or FAILED (n) last.
#include "utils/LipSync.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace KODI::UTILS;

static int failed = 0;
static int checks = 0;
static void expect(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failed;
  }
}
static std::string L(const DeclaredLatency& d)
{
  return "(" + std::to_string(d.videoMs) + ", " + std::to_string(d.audioMs) + ", " +
         std::to_string(d.interlacedVideoMs) + ", " + std::to_string(d.interlacedAudioMs) + ")";
}
static void expectLatency(const std::vector<uint8_t>& edid, const DeclaredLatency& want, const std::string& what)
{
  const DeclaredLatency got = DeclaredLatencyOfEdid(edid);
  expect(got == want, what + ": " + L(got) + ", " + L(want) + " expected");
}

static void Sum(std::vector<uint8_t>& e, std::size_t at)
{
  unsigned int sum = 0;
  for (std::size_t i = at; i < at + 127; ++i)
    sum += e[i];
  e[at + 127] = static_cast<uint8_t>((256 - sum % 256) % 256);
}

// an EDID of an LG display (maker GSM, product 0x8012) whose extensions are CTA-861 ones of this revision, each with
// these data blocks
struct Ext
{
  std::vector<std::vector<uint8_t>> blocks;
  int revision = 3;
  bool badSum = false;
  int dtdOffset = -1; // byte 2, where it is not the end of the blocks
};
static std::vector<uint8_t> Edid(const std::vector<Ext>& exts, bool badBaseSum = false)
{
  std::vector<uint8_t> e(128 * (1 + exts.size()), 0);
  const uint8_t header[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
  std::copy(header, header + 8, e.begin());
  e[8] = 0x1E; // GSM
  e[9] = 0x6D;
  e[10] = 0x12;
  e[11] = 0x80;
  e[18] = 1;
  e[19] = 4;
  e[126] = static_cast<uint8_t>(exts.size());
  Sum(e, 0);
  if (badBaseSum)
    e[127] ^= 1;
  for (std::size_t x = 0; x < exts.size(); ++x)
  {
    const std::size_t at = 128 * (x + 1);
    e[at] = 0x02;
    e[at + 1] = static_cast<uint8_t>(exts[x].revision);
    std::size_t d = 4;
    for (const auto& b : exts[x].blocks)
    {
      for (const uint8_t byte : b)
        e[at + d++] = byte;
    }
    e[at + 2] = static_cast<uint8_t>(exts[x].dtdOffset >= 0 ? exts[x].dtdOffset : static_cast<int>(d));
    Sum(e, at);
    if (exts[x].badSum)
      e[at + 127] ^= 1;
  }
  return e;
}
// an HDMI VSDB: OUI 00-0C-03, physical address 1.0.0.0, no flags, no TMDS clock, byte 8 and what follows it; its
// length is what it holds unless given
static std::vector<uint8_t> Vsdb(uint8_t latencyFlags, const std::vector<uint8_t>& after, int length = -1)
{
  std::vector<uint8_t> b = {0, 0x03, 0x0C, 0x00, 0x10, 0x00, 0x00, 0x00, latencyFlags};
  b.insert(b.end(), after.begin(), after.end());
  b[0] = static_cast<uint8_t>((3 << 5) | (length >= 0 ? length : static_cast<int>(b.size()) - 1));
  return b;
}

static DisplayIdentity Lg()
{
  DisplayIdentity d;
  d.maker = 0x1E6D;
  d.product = 0x8012;
  d.model = "LG TV";
  return d;
}
static DisplayIdentity Receiver()
{
  DisplayIdentity d;
  d.maker = 0x10AC; // a maker of a receiver
  d.product = 0x0047;
  d.model = "AVR";
  return d;
}
static SoundOutput Out(const std::string& device, SoundOutput::Kind kind, bool open)
{
  SoundOutput o;
  o.device = device;
  o.kind = kind;
  o.open = open;
  return o;
}

static void Edids()
{
  const DeclaredLatency none;
  // progressive only: 41 is 80 ms, 11 is 20 ms
  expectLatency(Edid({{{Vsdb(0x80, {41, 11})}}}), {80, 20, -1, -1}, "progressive latencies");
  // and interlaced: 81 is 160 ms, 21 is 40 ms
  expectLatency(Edid({{{Vsdb(0xC0, {41, 11, 81, 21})}}}), {80, 20, 160, 40}, "progressive and interlaced");
  // (with HDMI_Video_present and other bits of byte 8 set beside them)
  expectLatency(Edid({{{Vsdb(0xA0 | 0x0F, {41, 11, 0, 0})}}}), {80, 20, -1, -1}, "byte 8 with other bits");
  // the bytes are there, the flag is not
  expectLatency(Edid({{{Vsdb(0x00, {41, 11, 81, 21})}}}), none, "Latency_Fields_Present off");
  // the interlaced flag without the other one counts for nothing
  expectLatency(Edid({{{Vsdb(0x40, {41, 11, 81, 21})}}}), none, "I_Latency_Fields_Present alone");
  // the values: 0 not known, 1 is 0 ms, 251 is 500 ms, 252 to 255 nothing
  expectLatency(Edid({{{Vsdb(0x80, {0, 11})}}}), {-1, 20, -1, -1}, "video latency 0: not known");
  expectLatency(Edid({{{Vsdb(0x80, {1, 1})}}}), {0, 0, -1, -1}, "latency 1: 0 ms");
  expectLatency(Edid({{{Vsdb(0x80, {251, 251})}}}), {500, 500, -1, -1}, "latency 251: 500 ms");
  expectLatency(Edid({{{Vsdb(0x80, {252, 254})}}}), none, "latency 252 and 254: not defined");
  expectLatency(Edid({{{Vsdb(0x80, {255, 255})}}}), none, "latency 255: no video, no audio");
  expectLatency(Edid({{{Vsdb(0xC0, {41, 11, 255, 0})}}}), {80, 20, -1, -1}, "interlaced 255 and 0");
  // a block too short for what its flags say: nothing beyond its length is read
  expectLatency(Edid({{{Vsdb(0x80, {41}), {0x22, 9, 9}}}}), none, "a VSDB of 9 bytes: no audio latency, none read");
  expectLatency(Edid({{{Vsdb(0xC0, {41, 11, 81}), {0x22, 9, 9}}}}), {80, 20, -1, -1},
                "a VSDB of 11 bytes: no interlaced audio latency, no interlaced read");
  expectLatency(Edid({{{Vsdb(0x80, {41, 11}, 7)}}}), none, "a VSDB of 7 bytes: byte 8 not in it");
  // where it is: after other blocks, after the HDMI Forum one, not in a block of another OUI, in a second extension
  const std::vector<uint8_t> video = {0x42, 0x10, 0x1F};
  const std::vector<uint8_t> forum = {0x67, 0xD8, 0x5D, 0xC4, 0x01, 0x78, 0x80, 0x00};
  expectLatency(Edid({{{video, forum, Vsdb(0x80, {41, 11})}}}), {80, 20, -1, -1}, "after other blocks");
  std::vector<uint8_t> other = Vsdb(0x80, {41, 11});
  other[1] = 0x46;
  other[2] = 0xD0;
  other[3] = 0x00;
  expectLatency(Edid({{{other}}}), none, "a VSDB of another OUI (Dolby's)");
  expectLatency(Edid({{{video}}, {{Vsdb(0xC0, {41, 11, 81, 21})}}}), {80, 20, 160, 40}, "in the second extension");
  expectLatency(Edid({{{Vsdb(0x80, {41, 11})}}, {{Vsdb(0x80, {91, 11})}}}), {80, 20, -1, -1}, "the first VSDB");
  // what is not trusted
  expectLatency(Edid({{{Vsdb(0x80, {41, 11})}}}, true), none, "a base block whose checksum is wrong");
  Ext bad{{Vsdb(0x80, {41, 11})}};
  bad.badSum = true;
  expectLatency(Edid({bad}), none, "an extension whose checksum is wrong");
  Ext rev2{{Vsdb(0x80, {41, 11})}};
  rev2.revision = 2;
  expectLatency(Edid({rev2}), none, "a CTA-861 extension of revision 2 (no data blocks)");
  Ext past{{video, Vsdb(0x80, {41, 11})}};
  past.dtdOffset = 4 + 4 + 8; // the collection ends inside the VSDB
  expectLatency(Edid({past}), none, "a VSDB that runs past the data block collection");
  Ext beyond{{Vsdb(0x80, {41, 11})}};
  beyond.dtdOffset = 200; // more than an extension holds
  expectLatency(Edid({beyond}), {80, 20, -1, -1}, "byte 2 beyond the extension");
  std::vector<uint8_t> cut = Edid({{{Vsdb(0x80, {41, 11})}}});
  cut.resize(128);
  expectLatency(cut, none, "an EDID that says it has an extension, cut at 128 bytes");
  expectLatency({}, none, "no EDID");
  std::vector<uint8_t> noHeader = Edid({{{Vsdb(0x80, {41, 11})}}});
  noHeader[1] = 0;
  expectLatency(noHeader, none, "no EDID header");
}

static void Choices()
{
  const DisplayIdentity tv = Lg();
  const DeclaredLatency prog{80, 20, -1, -1};
  const DeclaredLatency both{80, 20, 160, 40};
  const auto analog = Out("ALSA:@:CARD=PCH,DEV=0", SoundOutput::Kind::OTHER, true);
  SoundOutput onTv = Out("ALSA:hdmi:CARD=NVidia,DEV=1", SoundOutput::Kind::DISPLAY, true);
  onTv.identity = tv;
  SoundOutput onReceiver = Out("ALSA:hdmi:CARD=PCH,DEV=0", SoundOutput::Kind::DISPLAY, true);
  onReceiver.identity = Receiver();
  const auto ms = [](const LipSyncChoice& c) { return std::to_string(c.ms) + " ms (" + c.detail + ")"; };

  // off: nothing, whatever the rest says
  for (const auto& sound : {analog, onReceiver, onTv})
  {
    for (const bool interlaced : {false, true})
    {
      const LipSyncChoice c = ChooseLipSync(false, 0.0f, interlaced, both, tv, {sound});
      expect(c.ms == 0 && c.why == LipSyncWhy::OFF, "off: nothing added for " + sound.device + ": " + ms(c));
    }
  }
  // a display latency of advancedsettings.xml wins
  for (const float manual : {50.0f, -30.0f})
  {
    const LipSyncChoice c = ChooseLipSync(true, manual, false, prog, tv, {analog});
    expect(c.ms == 0 && c.why == LipSyncWhy::MANUAL, "a display latency of advancedsettings.xml: " + ms(c));
  }
  // not declared, or no display known
  {
    const LipSyncChoice c = ChooseLipSync(true, 0.0f, false, DeclaredLatency{}, tv, {analog});
    expect(c.ms == 0 && c.why == LipSyncWhy::NOT_DECLARED, "no latency declared: " + ms(c));
    const LipSyncChoice d = ChooseLipSync(true, 0.0f, false, prog, DisplayIdentity{}, {analog});
    expect(d.ms == 0 && d.why == LipSyncWhy::NOT_DECLARED, "no display known: " + ms(d));
  }
  // no output open
  {
    const LipSyncChoice c =
        ChooseLipSync(true, 0.0f, false, prog, tv, {Out("ALSA:@:CARD=PCH,DEV=0", SoundOutput::Kind::OTHER, false)});
    expect(c.ms == 0 && c.why == LipSyncWhy::NO_SOUND, "no output open: " + ms(c));
  }
  // the display plays it: nothing (also where only one of the two has a name)
  {
    const LipSyncChoice c = ChooseLipSync(true, 0.0f, false, prog, tv, {onTv});
    expect(c.ms == 0 && c.why == LipSyncWhy::SOUND_ON_DISPLAY, "the sound on the display: " + ms(c));
    SoundOutput unnamed = onTv;
    unnamed.identity.model.clear();
    const LipSyncChoice d = ChooseLipSync(true, 0.0f, false, prog, tv, {unnamed});
    expect(d.ms == 0 && d.why == LipSyncWhy::SOUND_ON_DISPLAY, "the sound on the display, its ELD unnamed: " + ms(d));
  }
  // another display (a receiver on its own output): delayed
  {
    const LipSyncChoice c = ChooseLipSync(true, 0.0f, false, prog, tv, {onReceiver});
    expect(c.ms == 80 && c.why == LipSyncWhy::APPLIES, "the sound on a receiver of its own: " + ms(c));
  }
  // an HDMI output whose display is not known: nothing
  {
    SoundOutput unknown = onTv;
    unknown.identity = DisplayIdentity{};
    const LipSyncChoice c = ChooseLipSync(true, 0.0f, false, prog, tv, {unknown});
    expect(c.ms == 0 && c.why == LipSyncWhy::SOUND_NOT_KNOWN, "an HDMI output, its display not known: " + ms(c));
  }
  // no graphics output (ALSA says so): delayed
  {
    const LipSyncChoice c = ChooseLipSync(true, 0.0f, false, prog, tv, {analog});
    expect(c.ms == 80 && c.why == LipSyncWhy::APPLIES, "an analogue output: " + ms(c));
  }
  // a USB sound card named as the display names itself (AR glasses): nothing; another one: delayed
  {
    SoundOutput glasses = Out("ALSA:@:CARD=TV,DEV=0", SoundOutput::Kind::OTHER, true);
    glasses.usbCard = true;
    glasses.cardName = "lg tv";
    const LipSyncChoice c = ChooseLipSync(true, 0.0f, false, prog, tv, {glasses});
    expect(c.ms == 0 && c.why == LipSyncWhy::SOUND_ON_DISPLAY, "the display's own USB sound card: " + ms(c));
    glasses.cardName = "USB Audio DAC";
    const LipSyncChoice d = ChooseLipSync(true, 0.0f, false, prog, tv, {glasses});
    expect(d.ms == 80 && d.why == LipSyncWhy::APPLIES, "a USB sound card of its own: " + ms(d));
    glasses.cardName = "lg tv";
    glasses.usbCard = false;
    const LipSyncChoice e = ChooseLipSync(true, 0.0f, false, prog, tv, {glasses});
    expect(e.ms == 80 && e.why == LipSyncWhy::APPLIES, "a card of the display's name, not on USB: " + ms(e));
  }
  // sound servers: Bluetooth delayed, anything else not known
  for (const char* bt : {"PULSE:bluez_sink.00_11_22_33_44_55.a2dp_sink", "PIPEWIRE:bluez_output.00_11_22_33_44_55.1"})
  {
    const LipSyncChoice c = ChooseLipSync(true, 0.0f, false, prog, tv, {Out(bt, SoundOutput::Kind::OTHER, true)});
    expect(c.ms == 80 && c.why == LipSyncWhy::APPLIES, std::string("Bluetooth ") + bt + ": " + ms(c));
  }
  {
    const LipSyncChoice c = ChooseLipSync(
        true, 0.0f, false, prog, tv,
        {Out("PULSE:alsa_output.pci-0000_01_00.1.hdmi-stereo", SoundOutput::Kind::OTHER, true)});
    expect(c.ms == 0 && c.why == LipSyncWhy::SOUND_NOT_KNOWN, "a PulseAudio output that is not Bluetooth: " + ms(c));
  }
  // an output whose kind is not known
  {
    const LipSyncChoice c =
        ChooseLipSync(true, 0.0f, false, prog, tv, {Out("ALSA:sysdefault", SoundOutput::Kind::UNKNOWN, true)});
    expect(c.ms == 0 && c.why == LipSyncWhy::SOUND_NOT_KNOWN, "an output not known: " + ms(c));
  }
  // interlaced modes: their own latency where declared, else the progressive one
  {
    const LipSyncChoice c = ChooseLipSync(true, 0.0f, true, both, tv, {analog});
    expect(c.ms == 160, "interlaced, declared: " + ms(c));
    const LipSyncChoice d = ChooseLipSync(true, 0.0f, true, prog, tv, {analog});
    expect(d.ms == 80, "interlaced, not declared: the progressive one: " + ms(d));
    const LipSyncChoice e = ChooseLipSync(true, 0.0f, false, both, tv, {analog});
    expect(e.ms == 80, "progressive, interlaced declared too: " + ms(e));
  }
  // the output that is open, not the first one
  {
    SoundOutput settingsOne = onTv;
    settingsOne.open = false;
    const LipSyncChoice c = ChooseLipSync(true, 0.0f, false, prog, tv, {settingsOne, analog});
    expect(c.ms == 80 && c.why == LipSyncWhy::APPLIES, "the open output, second in the list: " + ms(c));
    SoundOutput notOpen = analog;
    notOpen.open = false;
    const LipSyncChoice d = ChooseLipSync(true, 0.0f, false, prog, tv, {notOpen, onTv});
    expect(d.ms == 0 && d.why == LipSyncWhy::SOUND_ON_DISPLAY, "the open output is the display's: " + ms(d));
  }
  // a declared latency of 0 ms: 0 added
  {
    const LipSyncChoice c = ChooseLipSync(true, 0.0f, false, DeclaredLatency{0, 0, -1, -1}, tv, {analog});
    expect(c.ms == 0 && c.why == LipSyncWhy::APPLIES, "a declared latency of 0 ms: " + ms(c));
  }
}

int main(int argc, char** argv)
{
  Edids();
  Choices();
  // real EDIDs: <file>=<progressive ms>[,<interlaced ms>]
  for (int i = 1; i < argc; ++i)
  {
    const std::string arg = argv[i];
    const size_t eq = arg.rfind('=');
    if (eq == std::string::npos)
    {
      expect(false, "argument " + arg + ": no =");
      continue;
    }
    const std::string file = arg.substr(0, eq);
    const std::string want = arg.substr(eq + 1);
    const size_t comma = want.find(',');
    const int progressive = std::stoi(want.substr(0, comma));
    const int interlaced = comma == std::string::npos ? -1 : std::stoi(want.substr(comma + 1));
    std::ifstream in(file, std::ios::binary);
    const std::vector<uint8_t> edid((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    expect(!edid.empty(), file + ": read");
    const DeclaredLatency got = DeclaredLatencyOfEdid(edid);
    std::printf("%s: %s\n", file.c_str(), L(got).c_str());
    expect(got.videoMs == progressive && got.interlacedVideoMs == interlaced,
           file + ": video latency " + std::to_string(got.videoMs) + "/" + std::to_string(got.interlacedVideoMs) +
               ", " + want + " expected");
  }
  if (failed)
    std::printf("FAILED (%d of %d)\n", failed, checks);
  else
    std::printf("ALL PASSED: %d checks\n", checks);
  return failed ? 1 : 0;
}
