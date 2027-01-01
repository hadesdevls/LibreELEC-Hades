/*
 *  Copyright (C) 2026 Hades
 *  This file is part of LibreELEC Hades.
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// The microphones that ALSA has and what they give (Sinks/alsa/ALSAMicrophone.cpp), with cards that are made up here: only
// the declarations of ALSA are used, and nothing opens a device.

#include "cores/AudioEngine/Sinks/alsa/ALSAMicrophone.h"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <alsa/asoundlib.h>

namespace
{
struct Control
{
  std::string name;
  bool number{false}; //!< or yes and no
  std::vector<long> values;
  long least{0};
  long most{1};
  bool writable{true};
  bool refuses{false};
};
struct Device
{
  int number;
  std::string name;
  bool captures{true};
};
struct Card
{
  int number;
  std::string id;
  std::string name;
  std::vector<Device> devices;
  std::vector<Control> controls{};
  bool opens{true};
};
std::vector<Card> cards;

// What the device that is opened is, and what comes out of it
struct
{
  int openError{0};
  std::set<snd_pcm_format_t> formats{SND_PCM_FORMAT_S16_LE};
  std::set<unsigned int> rates{48000};
  unsigned int channels{1};
  snd_pcm_state_t state{SND_PCM_STATE_RUNNING};
  std::vector<unsigned char> bytes;
  std::vector<snd_pcm_sframes_t> reads; //!< what each one returns: frames, or an error
  size_t given{0};
  int waits{1};
  // what has been asked for
  snd_pcm_format_t format{SND_PCM_FORMAT_UNKNOWN};
  unsigned int rate{0};
  snd_pcm_uframes_t period{0};
  snd_pcm_uframes_t buffer{0};
  int prepares{0};
  int starts{0};
  int drops{0};
  int open{0};
  int ctls{0};
  int spaces{0};
} pcm;

int checks = 0;
int failed = 0;
void Check(bool good, const std::string& what)
{
  ++checks;
  if (good)
    return;
  ++failed;
  std::printf("FAIL: %s\n", what.c_str());
}
} // namespace

struct _snd_ctl
{
  Card* card;
};
struct _snd_pcm
{
};
struct _snd_pcm_hw_params
{
  int all;
};
struct _snd_ctl_card_info
{
  const Card* card;
};
struct _snd_pcm_info
{
  unsigned int device;
  const Device* found;
};
struct _snd_ctl_elem_list
{
  Card* card;
  unsigned int space;
  void* rows;
};
struct _snd_ctl_elem_info
{
  unsigned int number;
  const Control* control;
};
struct _snd_ctl_elem_value
{
  unsigned int number;
  long values[16];
};

extern "C"
{
int snd_card_next(int* number)
{
  const auto next = std::ranges::find_if(cards, [&](const Card& card) { return card.number > *number; });
  *number = next == cards.end() ? -1 : next->number;
  return 0;
}
int snd_ctl_open(snd_ctl_t** ctl, const char* name, int mode)
{
  const std::string asked(name);
  const auto card = std::ranges::find_if(cards, [&](const Card& one)
                                         { return asked == "hw:" + std::to_string(one.number) || asked == "hw:CARD=" + one.id; });
  if (mode != SND_CTL_NONBLOCK || card == cards.end() || !card->opens)
    return -ENODEV;
  ++pcm.ctls;
  *ctl = new _snd_ctl{&*card};
  return 0;
}
int snd_ctl_close(snd_ctl_t* ctl)
{
  --pcm.ctls;
  delete ctl;
  return 0;
}
size_t snd_ctl_card_info_sizeof() { return sizeof(_snd_ctl_card_info); }
int snd_ctl_card_info(snd_ctl_t* ctl, snd_ctl_card_info_t* info)
{
  info->card = ctl->card;
  return 0;
}
const char* snd_ctl_card_info_get_id(const snd_ctl_card_info_t* info) { return info->card->id.c_str(); }
const char* snd_ctl_card_info_get_name(const snd_ctl_card_info_t* info) { return info->card->name.c_str(); }
int snd_ctl_pcm_next_device(snd_ctl_t* ctl, int* device)
{
  const auto next = std::ranges::find_if(ctl->card->devices, [&](const Device& one) { return one.number > *device; });
  *device = next == ctl->card->devices.end() ? -1 : next->number;
  return 0;
}
size_t snd_pcm_info_sizeof() { return sizeof(_snd_pcm_info); }
void snd_pcm_info_set_device(snd_pcm_info_t* info, unsigned int device) { info->device = device; }
void snd_pcm_info_set_subdevice(snd_pcm_info_t*, unsigned int) {}
void snd_pcm_info_set_stream(snd_pcm_info_t*, snd_pcm_stream_t stream) { Check(stream == SND_PCM_STREAM_CAPTURE, "only who listens is asked for"); }
int snd_ctl_pcm_info(snd_ctl_t* ctl, snd_pcm_info_t* info)
{
  const auto device = std::ranges::find(ctl->card->devices, static_cast<int>(info->device), &Device::number);
  if (device == ctl->card->devices.end() || !device->captures)
    return -ENOENT;
  info->found = &*device;
  return 0;
}
const char* snd_pcm_info_get_name(const snd_pcm_info_t* info) { return info->found->name.c_str(); }

size_t snd_ctl_elem_list_sizeof() { return sizeof(_snd_ctl_elem_list); }
int snd_ctl_elem_list(snd_ctl_t* ctl, snd_ctl_elem_list_t* list)
{
  list->card = ctl->card;
  return 0;
}
unsigned int snd_ctl_elem_list_get_count(const snd_ctl_elem_list_t* list) { return list->card->controls.size(); }
unsigned int snd_ctl_elem_list_get_used(const snd_ctl_elem_list_t* list)
{
  return std::min<unsigned int>(list->space, list->card->controls.size());
}
int snd_ctl_elem_list_alloc_space(snd_ctl_elem_list_t* list, unsigned int entries)
{
  ++pcm.spaces;
  list->rows = std::malloc(entries);
  list->space = entries;
  return 0;
}
void snd_ctl_elem_list_free_space(snd_ctl_elem_list_t* list)
{
  --pcm.spaces;
  std::free(list->rows);
  list->rows = nullptr;
}
const char* snd_ctl_elem_list_get_name(const snd_ctl_elem_list_t* list, unsigned int i) { return list->card->controls.at(i).name.c_str(); }
unsigned int snd_ctl_elem_list_get_numid(const snd_ctl_elem_list_t*, unsigned int i) { return i + 1; }
size_t snd_ctl_elem_info_sizeof() { return sizeof(_snd_ctl_elem_info); }
void snd_ctl_elem_info_clear(snd_ctl_elem_info_t* info) { *info = {}; }
void snd_ctl_elem_info_set_numid(snd_ctl_elem_info_t* info, unsigned int number) { info->number = number; }
int snd_ctl_elem_info(snd_ctl_t* ctl, snd_ctl_elem_info_t* info)
{
  info->control = &ctl->card->controls.at(info->number - 1);
  return 0;
}
int snd_ctl_elem_info_is_writable(const snd_ctl_elem_info_t* info) { return info->control->writable; }
int snd_ctl_elem_info_is_readable(const snd_ctl_elem_info_t*) { return 1; }
snd_ctl_elem_type_t snd_ctl_elem_info_get_type(const snd_ctl_elem_info_t* info)
{
  return info->control->number ? SND_CTL_ELEM_TYPE_INTEGER : SND_CTL_ELEM_TYPE_BOOLEAN;
}
unsigned int snd_ctl_elem_info_get_count(const snd_ctl_elem_info_t* info) { return info->control->values.size(); }
long snd_ctl_elem_info_get_min(const snd_ctl_elem_info_t* info) { return info->control->least; }
long snd_ctl_elem_info_get_max(const snd_ctl_elem_info_t* info) { return info->control->most; }
size_t snd_ctl_elem_value_sizeof() { return sizeof(_snd_ctl_elem_value); }
void snd_ctl_elem_value_clear(snd_ctl_elem_value_t* value) { *value = {}; }
void snd_ctl_elem_value_set_numid(snd_ctl_elem_value_t* value, unsigned int number) { value->number = number; }
int snd_ctl_elem_read(snd_ctl_t* ctl, snd_ctl_elem_value_t* value)
{
  std::ranges::copy(ctl->card->controls.at(value->number - 1).values, value->values);
  return 0;
}
int snd_ctl_elem_write(snd_ctl_t* ctl, snd_ctl_elem_value_t* value)
{
  auto& control = ctl->card->controls.at(value->number - 1);
  if (control.refuses)
    return -EPERM;
  std::copy_n(value->values, control.values.size(), control.values.begin());
  return 1;
}
int snd_ctl_elem_value_get_boolean(const snd_ctl_elem_value_t* value, unsigned int i) { return static_cast<int>(value->values[i]); }
long snd_ctl_elem_value_get_integer(const snd_ctl_elem_value_t* value, unsigned int i) { return value->values[i]; }
void snd_ctl_elem_value_set_boolean(snd_ctl_elem_value_t* value, unsigned int i, long to) { value->values[i] = to; }
void snd_ctl_elem_value_set_integer(snd_ctl_elem_value_t* value, unsigned int i, long to) { value->values[i] = to; }

int snd_pcm_open(snd_pcm_t** to, const char*, snd_pcm_stream_t stream, int mode)
{
  Check(stream == SND_PCM_STREAM_CAPTURE && mode == SND_PCM_NONBLOCK, "it is opened to listen, and nobody waits for it");
  if (pcm.openError)
    return pcm.openError;
  ++pcm.open;
  *to = new _snd_pcm;
  return 0;
}
int snd_pcm_close(snd_pcm_t* one)
{
  --pcm.open;
  delete one;
  return 0;
}
size_t snd_pcm_hw_params_sizeof() { return sizeof(_snd_pcm_hw_params); }
int snd_pcm_hw_params_any(snd_pcm_t*, snd_pcm_hw_params_t*) { return 0; }
int snd_pcm_hw_params_set_access(snd_pcm_t*, snd_pcm_hw_params_t*, snd_pcm_access_t access)
{
  return access == SND_PCM_ACCESS_RW_INTERLEAVED ? 0 : -EINVAL;
}
int snd_pcm_hw_params_test_format(snd_pcm_t*, snd_pcm_hw_params_t*, snd_pcm_format_t format) { return pcm.formats.count(format) ? 0 : -EINVAL; }
int snd_pcm_hw_params_set_format(snd_pcm_t*, snd_pcm_hw_params_t*, snd_pcm_format_t format)
{
  pcm.format = format;
  return pcm.formats.count(format) ? 0 : -EINVAL;
}
int snd_pcm_hw_params_test_rate(snd_pcm_t*, snd_pcm_hw_params_t*, unsigned int rate, int) { return pcm.rates.count(rate) ? 0 : -EINVAL; }
int snd_pcm_hw_params_set_rate(snd_pcm_t*, snd_pcm_hw_params_t*, unsigned int rate, int)
{
  pcm.rate = rate;
  return pcm.rates.count(rate) ? 0 : -EINVAL;
}
int snd_pcm_hw_params_set_channels_first(snd_pcm_t*, snd_pcm_hw_params_t*, unsigned int* channels)
{
  *channels = pcm.channels;
  return 0;
}
int snd_pcm_hw_params_set_period_size_near(snd_pcm_t*, snd_pcm_hw_params_t*, snd_pcm_uframes_t* period, int*)
{
  pcm.period = *period;
  return 0;
}
int snd_pcm_hw_params_set_buffer_size_near(snd_pcm_t*, snd_pcm_hw_params_t*, snd_pcm_uframes_t* buffer)
{
  pcm.buffer = *buffer;
  return 0;
}
int snd_pcm_hw_params(snd_pcm_t*, snd_pcm_hw_params_t*) { return 0; }
int snd_pcm_drop(snd_pcm_t*) { return ++pcm.drops, 0; }
int snd_pcm_prepare(snd_pcm_t*) { return ++pcm.prepares, 0; }
int snd_pcm_start(snd_pcm_t*) { return ++pcm.starts, 0; }
snd_pcm_state_t snd_pcm_state(snd_pcm_t*) { return pcm.state; }
int snd_pcm_wait(snd_pcm_t*, int ms)
{
  Check(ms > 0 && ms <= 200, "nobody waits for long");
  return pcm.waits;
}
snd_pcm_sframes_t snd_pcm_readi(snd_pcm_t*, void* to, snd_pcm_uframes_t most)
{
  if (pcm.reads.empty())
    return -EAGAIN;
  const auto next = pcm.reads.front();
  pcm.reads.erase(pcm.reads.begin());
  if (next <= 0)
    return next;
  if (static_cast<snd_pcm_uframes_t>(next) > most)
    std::abort();
  const size_t width = snd_pcm_format_physical_width(pcm.format) / 8 * pcm.channels;
  std::memcpy(to, pcm.bytes.data() + pcm.given, next * width);
  pcm.given += next * width;
  return next;
}
int snd_pcm_format_physical_width(snd_pcm_format_t format)
{
  return format == SND_PCM_FORMAT_S16_LE ? 16 : format == SND_PCM_FORMAT_S24_3LE ? 24 : 32;
}
}

using namespace AE::MEASURE;
using Trouble = Listener::Trouble;

namespace
{
void Fresh()
{
  cards.clear();
  pcm = {};
}
const Microphone ONE{"hw:CARD=Mic,DEV=0", "Mic", true};

void TestWhich()
{
  Fresh();
  cards = {{0, "PCH", "HD Audio", {{0, "ALC4080"}, {2, "Alt"}, {3, "HDMI 0", false}}},
           {2, "UMIK1", "UMIK-1", {{0, "USB Audio"}}},
           {3, "UMIK1_1", "UMIK-1", {{0, "USB Audio"}}},
           {4, "Gone", "Gone", {{0, "USB Audio"}}, {}, false},
           {7, "HDMI", "NVidia", {{3, "HDMI 0", false}}}};
  const auto all = Microphones();
  std::string told;
  for (const auto& one : all)
    told += one.name + " = " + one.device + "; ";
  Check(told == "HD Audio = hw:CARD=PCH,DEV=0; HD Audio, Alt = hw:CARD=PCH,DEV=2; UMIK-1 = hw:CARD=UMIK1,DEV=0; "
                "UMIK-1 (2) = hw:CARD=UMIK1_1,DEV=0; ",
        "the microphones that there are, each one with a name of its own: " + told);
  Check(pcm.ctls == 0, "and no card is left open");
}

void TestOpen()
{
  const auto why = [](auto change)
  {
    Fresh();
    change();
    Trouble trouble{};
    const auto listener = Listener::Open(ONE, trouble);
    return listener ? Trouble::NONE : trouble;
  };
  Check(why([] { pcm.openError = -EBUSY; }) == Trouble::BUSY, "another program has it");
  Check(why([] { pcm.openError = -ENODEV; }) == Trouble::GONE, "it is not there");
  Check(why([] { pcm.formats = {SND_PCM_FORMAT_S16_BE}; }) == Trouble::STRANGE, "a format that is not read");
  Check(why([] { pcm.rates = {8000}; }) == Trouble::STRANGE, "a telephone");
  Check(why([] { pcm.channels = 12; }) == Trouble::STRANGE, "a mixing desk");
  Check(why([] {}) == Trouble::NONE, "a usual one");
  Check(pcm.open == 0, "none is left open");

  const auto takes = [](std::set<unsigned int> rates)
  {
    Fresh();
    pcm.rates = std::move(rates);
    Trouble trouble{};
    const auto listener = Listener::Open(ONE, trouble);
    return listener ? listener->Rate() : 0;
  };
  Check(takes({44100, 48000, 96000}) == 48000, "at the rate of a film where it can");
  Check(takes({44100}) == 44100, "or at the one that it has");
  Check(takes({16000}) == 16000, "also a webcam");
  Check(pcm.period == 320 && pcm.buffer == 16000, "a fiftieth of a second at a time, and one second kept");
}

std::vector<float> Reads(snd_pcm_format_t format, std::vector<unsigned char> bytes, snd_pcm_sframes_t frames)
{
  Fresh();
  pcm.formats = {format};
  pcm.bytes = std::move(bytes);
  pcm.reads = {frames};
  Trouble trouble{};
  const auto listener = Listener::Open(ONE, trouble);
  std::vector<float> all;
  if (!listener || listener->Start() != Trouble::NONE || listener->Read(all) != Trouble::NONE)
    return {99};
  return all;
}

void TestNumbers()
{
  const std::vector<float> wanted{0.5f, -0.25f, -1.f};
  Check(Reads(SND_PCM_FORMAT_S16_LE, {0, 0x40, 0, 0xE0, 0, 0x80}, 3) == wanted, "16 bits");
  Check(Reads(SND_PCM_FORMAT_S24_3LE, {0, 0, 0x40, 0, 0, 0xE0, 0, 0, 0x80}, 3) == wanted, "24 bits in three bytes");
  Check(Reads(SND_PCM_FORMAT_S24_LE, {0, 0, 0x40, 0xFF, 0, 0, 0xE0, 0, 0, 0, 0x80, 0x7F}, 3) == wanted,
        "24 bits in four, whatever there is in the last one");
  Check(Reads(SND_PCM_FORMAT_S32_LE, {0, 0, 0, 0x40, 0, 0, 0, 0xE0, 0, 0, 0, 0x80}, 3) == wanted, "32 bits");
  const float floats[]{0.5f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 1e30f, -1.f};
  std::vector<unsigned char> bytes(sizeof(floats));
  std::memcpy(bytes.data(), floats, sizeof(floats));
  Check(Reads(SND_PCM_FORMAT_FLOAT_LE, bytes, 5) == std::vector<float>{0.5f, 0, 0, 0, -1.f}, "floats, and what is no number is nothing");
  // (the best one that it has)
  Fresh();
  pcm.formats = {SND_PCM_FORMAT_S16_LE, SND_PCM_FORMAT_S24_3LE, SND_PCM_FORMAT_FLOAT_LE};
  Trouble trouble{};
  const auto listener = Listener::Open(ONE, trouble);
  Check(listener && pcm.format == SND_PCM_FORMAT_S24_3LE, "of several, the finest whole numbers");
}

void TestReading()
{
  Fresh();
  pcm.channels = 2;
  pcm.bytes.resize(960 * 4 * 3, 1);
  Trouble trouble{};
  auto listener = Listener::Open(ONE, trouble);
  std::vector<float> all;
  Check(listener && listener->Channels() == 2 && listener->Start() == Trouble::NONE && pcm.drops == 1 && pcm.starts == 1,
        "it begins from nothing");
  pcm.reads = {960, 960, 100};
  Check(listener->Read(all) == Trouble::NONE && all.size() == 2 * 2020, "all that has come is read at once");
  pcm.waits = 0;
  Check(listener->Read(all) == Trouble::NONE && all.empty(), "nothing has come yet");
  pcm.waits = 1;
  pcm.reads = {-EAGAIN};
  Check(listener->Read(all) == Trouble::NONE && all.empty(), "nor now");
  pcm.reads = {-EPIPE};
  const int before = pcm.starts;
  Check(listener->Read(all) == Trouble::NONE && all.empty() && pcm.starts == before + 1, "after a part that is lost it goes on");
  pcm.reads = {-ENODEV};
  Check(listener->Read(all) == Trouble::GONE, "it is pulled out");
  pcm.state = SND_PCM_STATE_DISCONNECTED;
  Check(listener->Read(all) == Trouble::GONE, "and it stays so");
  listener.reset();
  Check(pcm.open == 0, "it is closed");
}

void TestQuieten()
{
  Fresh();
  const std::vector<Control> before{{"Auto Gain Control", false, {1}},
                                    {"Mic Capture Switch", false, {0, 1}},
                                    {"Mic Capture Volume", true, {0, 40}, 0, 100},
                                    {"Line Capture Volume", true, {30}, 0, 100},
                                    {"Master Playback Volume", true, {0}, 0, 100},
                                    {"PCM Playback Switch", false, {0}},
                                    {"Fixed Capture Switch", false, {0}, 0, 1, false},
                                    {"Stubborn Capture Switch", false, {0}, 0, 1, true, true}};
  cards = {{1, "Mic", "Mic", {{0, "USB Audio"}}, before}};
  const auto told = []
  {
    std::string text;
    for (const auto& control : cards[0].controls)
      for (const long value : control.values)
        text += std::to_string(value) + " ";
    return text;
  };
  const std::string first = told();
  Trouble trouble{};
  auto listener = Listener::Open(ONE, trouble);
  Check(listener != nullptr, "it opens");
  Check(told() == "0 1 1 80 40 30 0 0 0 0 ",
        "it does not turn itself up, it hears, and nothing that plays is touched: " + told());
  Check(pcm.spaces == 0, "nothing is left of the list");
  cards[0].controls[3].values = {55};
  listener.reset();
  Check(told() == "1 0 1 0 40 55 0 0 0 0 ", "and all of it is put back, but what others changed: " + told());
  Check(pcm.ctls == 0, "the card is closed: " + std::to_string(pcm.ctls) + " " + first);
}
} // namespace

int main()
{
  TestWhich();
  TestOpen();
  TestNumbers();
  TestReading();
  TestQuieten();
  std::printf("MICROPHONE %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
  return failed != 0;
}
