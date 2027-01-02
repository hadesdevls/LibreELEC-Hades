// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
//
// How Kodi's ALSA sink opens an HDMI output for PCM at a rate, and in channels, that its display
// does not list (issue #84 and issue #41): the code of the tree, on a card that stands for the HDA
// HDMI codec of linux-9871 and linux-9918. The codec reads its two controls as the device is opened
// and offers that open what they say, and nothing else beyond the display.
#include "sink.h"
#include "cores/AudioEngine/Utils/AEChannelInfo.cpp"
#include "cores/AudioEngine/Utils/AEChannelsBeyondEld.h"
#include "cores/AudioEngine/Utils/AERatesBeyondEld.h"
#include "utils/log.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace
{
const std::string OUTPUT = "hdmi:CARD=PCH,DEV=0";
constexpr const char* CHANNELS = "Playback Channels Beyond ELD";
constexpr const char* RATE = "Playback Rate Beyond ELD";

struct Card
{
  std::set<unsigned int> listed{32000, 44100, 48000, 96000, 192000};
  std::set<unsigned int> converter{32000, 44100, 48000, 88200, 96000, 176400, 192000};
  std::map<std::string, long> controls{{CHANNELS, 0}, {RATE, 0}};
  bool refusesWrites{false};
  int refusesOpen{-1}; // the number of the open that fails
  bool refusesHardware{false};
  // what happened
  struct Open
  {
    std::set<unsigned int> rates;
    long channels;
    std::string params;
  };
  std::vector<Open> opens;
  int closes{0};
  std::vector<std::pair<std::string, long>> writes;
};
Card card;
struct Element
{
  std::string name;
  int device{-1};
  long value{0};
};
Element element;
int fails = 0;
int checks = 0;

void Check(bool good, const std::string& what)
{
  ++checks;
  if (!good)
  {
    ++fails;
    printf("FAIL: %s\n", what.c_str());
  }
}
} // namespace

// The calls of ALSA that the code under test makes
extern "C"
{
snd_config_t* snd_config = nullptr;
int snd_config_copy(snd_config_t** to, snd_config_t*) { *to = nullptr; return 0; }
int snd_config_delete(snd_config_t*) { return 0; }
int snd_ctl_open(snd_ctl_t** ctl, const char* name, int)
{
  *ctl = reinterpret_cast<snd_ctl_t*>(&element);
  return std::strcmp(name, "hw:3") == 0 ? 0 : -ENODEV;
}
int snd_ctl_close(snd_ctl_t*) { return 0; }
size_t snd_ctl_elem_value_sizeof() { return 64; }
void snd_ctl_elem_value_set_interface(snd_ctl_elem_value_t*, snd_ctl_elem_iface_t which)
{
  element = {};
  Check(which == SND_CTL_ELEM_IFACE_PCM, "a control of the PCM device");
}
void snd_ctl_elem_value_set_name(snd_ctl_elem_value_t*, const char* name) { element.name = name; }
void snd_ctl_elem_value_set_device(snd_ctl_elem_value_t*, unsigned int device) { element.device = device; }
void snd_ctl_elem_value_set_integer(snd_ctl_elem_value_t*, unsigned int, long value) { element.value = value; }
long snd_ctl_elem_value_get_integer(const snd_ctl_elem_value_t*, unsigned int) { return element.value; }
int snd_ctl_elem_read(snd_ctl_t*, snd_ctl_elem_value_t*)
{
  const auto it = card.controls.find(element.name);
  if (it == card.controls.end() || element.device != 7)
    return -ENOENT;
  element.value = it->second;
  return 0;
}
int snd_ctl_elem_write(snd_ctl_t*, snd_ctl_elem_value_t*)
{
  const auto it = card.controls.find(element.name);
  if (it == card.controls.end() || element.device != 7)
    return -ENOENT;
  if (card.refusesWrites)
    return -EPERM;
  it->second = element.value;
  card.writes.emplace_back(element.name, element.value);
  return 1;
}
size_t snd_pcm_info_sizeof() { return 64; }
int snd_pcm_info(snd_pcm_t*, snd_pcm_info_t*) { return 0; }
int snd_pcm_info_get_card(const snd_pcm_info_t*) { return 3; }
unsigned int snd_pcm_info_get_device(const snd_pcm_info_t*) { return 7; }
size_t snd_pcm_hw_params_sizeof() { return 64; }
int snd_pcm_hw_params_any(snd_pcm_t*, snd_pcm_hw_params_t*) { return 1; }
int snd_pcm_hw_params_test_rate(snd_pcm_t* pcm, snd_pcm_hw_params_t*, unsigned int rate, int)
{
  Check(pcm && !card.opens.empty(), "an output that is open is asked");
  return card.opens.back().rates.contains(rate) ? 0 : -EINVAL;
}
const char* snd_pcm_name(snd_pcm_t*) { return "the output"; }
int snd_pcm_close(snd_pcm_t*) { ++card.closes; return 0; }
int snd_pcm_set_chmap(snd_pcm_t*, const snd_pcm_chmap_t*) { return 0; }
int snd_pcm_nonblock(snd_pcm_t*, int) { return 0; }
}

// The rest of the sink, which is not under test
CAESinkALSA::CAESinkALSA() : m_pcm(nullptr) {}
CAESinkALSA::~CAESinkALSA() = default;
void CAESinkALSA::Deinitialize() {}
void CAESinkALSA::Stop() {}
void CAESinkALSA::GetDelay(AEDelayStatus&) {}
double CAESinkALSA::GetCacheTotal() { return 0; }
unsigned int CAESinkALSA::AddPackets(uint8_t**, unsigned int, unsigned int) { return 0; }
void CAESinkALSA::Drain() {}
bool CAESinkALSA::CanTakeBack() { return false; }
unsigned int CAESinkALSA::TakeBack(unsigned int) { return 0; }
void CAESinkALSA::Prepare(const char*) {}
AEDeviceType CAESinkALSA::AEDeviceTypeFromName(const std::string&) { return AE_DEVTYPE_HDMI; }
snd_pcm_chmap_t* CAESinkALSA::SelectALSAChannelMap(const CAEChannelInfo&) { return nullptr; }
CAEChannelInfo CAESinkALSA::GetChannelLayoutLegacy(const AEAudioFormat& format, unsigned int, unsigned int)
{
  return format.m_channelLayout;
}
CAEChannelInfo CAESinkALSA::GetChannelLayout(const AEAudioFormat& format, unsigned int)
{
  return format.m_channelLayout;
}
// The codec: what the display lists, and what the controls say at this moment (linux-9871, 9918)
bool CAESinkALSA::OpenPCMDevice(
    const std::string&, const std::string& params, int, snd_pcm_t** pcm, snd_config_t*)
{
  if (card.refusesOpen == static_cast<int>(card.opens.size()))
    return false;
  Card::Open open{card.listed, 0, params};
  if (const auto it = card.controls.find(RATE);
      it != card.controls.end() && card.converter.contains(it->second))
    open.rates.insert(it->second);
  if (const auto it = card.controls.find(CHANNELS); it != card.controls.end())
    open.channels = it->second;
  card.opens.push_back(open);
  *pcm = reinterpret_cast<snd_pcm_t*>(&card);
  return true;
}
// (snd_pcm_hw_params_set_rate_near())
bool CAESinkALSA::InitializeHW(const ALSAConfig& in, ALSAConfig& out)
{
  if (card.refusesHardware)
    return false;
  const auto& rates = card.opens.back().rates;
  out = in;
  out.periodSize = 1024;
  out.frameSize = in.channels * 4;
  out.sampleRate = *std::min_element(rates.begin(), rates.end(),
                                     [&](unsigned int a, unsigned int b) {
                                       return std::max(a, in.sampleRate) - std::min(a, in.sampleRate) <
                                              std::max(b, in.sampleRate) - std::min(b, in.sampleRate);
                                     });
  return true;
}
bool CAESinkALSA::InitializeSW(const ALSAConfig&) { return true; }

using namespace AE;
#include "sink.inc"

namespace
{
constexpr unsigned int SHORT_LIST = 0x57;
// What the user heard on the output: in stereo, and in all the channels
void Heard(unsigned int stereo, unsigned int surround)
{
  AE::PCM::RatesOfOutput rates;
  rates.beyond = {stereo, surround};
  rates.output.rates = SHORT_LIST;
  AE::PCM::CRatesBeyondEld::Set(OUTPUT, rates);
}

struct Result
{
  bool open;
  unsigned int rate;
  unsigned int channels;
};
Result Open(unsigned int rate,
            AEStdChLayout layout = AE_CH_LAYOUT_2_0,
            AEDataFormat data = AE_FMT_FLOAT,
            std::string device = OUTPUT)
{
  CAESinkALSA sink;
  AEAudioFormat format;
  format.m_dataFormat = data;
  format.m_sampleRate = rate;
  format.m_channelLayout = CAEChannelInfo(layout);
  const bool open = sink.Initialize(format, device);
  return {open, format.m_sampleRate, format.m_channelLayout.Count()};
}
bool Zero()
{
  return std::ranges::all_of(card.controls, [](const auto& control) { return control.second == 0; });
}
std::string Params()
{
  return card.opens.back().params;
}
void Begin()
{
  card = {};
  AE::PCM::CChannelsBeyondEld::Clear();
  Heard(0x28, 0x20);
}
} // namespace

int main()
{
  Begin();
  Result r = Open(176400);
  Check(r.open && r.rate == 176400, "a rate that was heard goes out as it is");
  Check(card.opens.size() == 2 && card.closes == 1, "opened again with the control");
  Check(card.writes == std::vector<std::pair<std::string, long>>{{RATE, 176400}, {RATE, 0}},
        "the rate in the control, and 0 back");
  Check(Params().ends_with("AES3=0x0c"), "it says 176.4 kHz");

  Begin();
  r = Open(48000);
  Check(r.rate == 48000 && card.opens.size() == 1 && card.writes.empty(),
        "a rate that is listed: one open and no control");

  Begin();
  Heard(0, 0);
  r = Open(176400);
  Check(r.rate == 192000 && card.opens.size() == 1 && card.writes.empty(), "off: as before");

  Begin();
  r = Open(88200, AE_CH_LAYOUT_5_1);
  Check(r.rate == 96000 && card.writes.empty(), "heard in stereo only");
  r = Open(176400, AE_CH_LAYOUT_5_1);
  Check(r.rate == 176400 && r.channels == 6, "heard in all the channels");

  Begin();
  r = Open(176400, AE_CH_LAYOUT_2_0, AE_FMT_RAW);
  Check(card.writes.empty() && card.opens.size() == 1, "passthrough asks for none");
  Begin();
  card.controls[RATE] = 176400;
  r = Open(48000, AE_CH_LAYOUT_2_0, AE_FMT_RAW);
  Check(Zero() && !card.opens.back().rates.contains(176400), "nor does it keep what was left there");

  // It never ends in silence
  Begin();
  card.converter.erase(176400);
  r = Open(176400);
  Check(r.open && r.rate == 192000 && Zero(), "a card without that rate: as its display lists");
  Check(Params().ends_with("AES3=0x0e"), "and it says 192 kHz");
  Begin();
  card.controls.erase(RATE);
  r = Open(176400);
  Check(r.open && r.rate == 192000 && Params().ends_with("AES3=0x0e"), "a kernel without the control");
  Begin();
  card.refusesWrites = true;
  r = Open(176400);
  Check(r.open && r.rate == 192000, "a control that cannot be written");

  // The output offers it already: nothing is asked
  Begin();
  card.listed.insert(176400);
  r = Open(176400);
  Check(r.rate == 176400 && card.opens.size() == 1 && card.writes.empty(), "offered by itself");

  // Kodi stopped in between: what it left
  Begin();
  card.controls[RATE] = 88200;
  r = Open(48000);
  Check(r.rate == 48000 && Zero() && card.opens.size() == 2, "0 written over what was left");
  Begin();
  card.controls[RATE] = 176400;
  r = Open(176400);
  Check(r.rate == 176400 && Zero() && card.opens.size() == 1, "what was left is what is wanted");

  // An output that does not open leaves the controls at 0
  Begin();
  card.refusesHardware = true;
  r = Open(176400);
  Check(!r.open && Zero(), "0 back when the hardware refuses");
  Begin();
  card.refusesOpen = 1;
  r = Open(176400);
  Check(!r.open && Zero(), "0 back when the second open fails");

  // With "Multichannel PCM on this output" (issue #41) at once
  Begin();
  AE::PCM::CChannelsBeyondEld::Set(OUTPUT, 6);
  r = Open(176400, AE_CH_LAYOUT_5_1);
  Check(r.rate == 176400 && card.opens.back().channels == 6 && card.opens.size() == 2 && Zero(),
        "channels and rate with one more open");
  Check(card.writes.size() == 4, "each control written and put back");
  Begin();
  AE::PCM::CChannelsBeyondEld::Set(OUTPUT, 6);
  r = Open(48000, AE_CH_LAYOUT_5_1);
  Check(r.rate == 48000 && card.opens.back().channels == 6 && Zero(), "the channels alone, as before");
  Begin();
  AE::PCM::CChannelsBeyondEld::Set(OUTPUT, 6);
  card.converter.erase(176400);
  r = Open(176400, AE_CH_LAYOUT_5_1);
  Check(r.rate == 192000 && card.opens.back().channels == 6 && Zero(),
        "the channels stay when the rate is refused");

  // Another output of the same card
  Begin();
  r = Open(176400, AE_CH_LAYOUT_2_0, AE_FMT_FLOAT, "hdmi:CARD=PCH,DEV=1");
  Check(r.rate == 192000 && card.writes.empty(), "another output: as before");

  if (fails)
    printf("RATES-SINK FAILED %d of %d\n", fails, checks);
  else
    printf("RATES-SINK PASSED %d checks\n", checks);
  return fails ? 1 : 0;
}
