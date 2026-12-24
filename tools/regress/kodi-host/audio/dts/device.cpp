// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades

#include "DVDStreamInfo.h"
#include "cores/VideoPlayer/DVDCodecs/Audio/DVDAudioCodecPassthrough.h"
#include "cores/VideoPlayer/DVDCodecs/DVDCodecs.h"
#include "utils/log.h"

#include <algorithm>
#include <string>
#include <vector>
using Info = CAEStreamInfo;
// Test both the data path and the capability check. The only device in this
// fixture is a local list of capabilities. No physical output is opened.
namespace RouteTest
{
using AEDataTypeList = std::vector<Info::DataType>;
using AEDataFormatList = std::vector<AEDataFormat>;
using AESampleRateList = std::vector<unsigned>;
struct CAEDeviceInfo
{
  std::string m_deviceName = "test";
  bool m_wantsIECPassthrough = true;
  AEDataTypeList m_streamTypes;
  AEDataFormatList m_dataFormats;
  AESampleRateList m_sampleRates;
};
using AEDeviceInfoList = std::vector<CAEDeviceInfo>;
struct MockSink
{
  std::string m_sinkName = "virtual";
  AEDeviceInfoList m_deviceInfoList;
};
struct AESinkDevice
{
  std::string driver, name;
};
struct CAESinkFactory
{
  static AESinkDevice ParseDevice(const std::string& id) { return {"virtual", id}; }
};
struct CActiveAESink
{
  std::vector<MockSink> sinks{{"virtual", {CAEDeviceInfo()}}};
  const std::vector<MockSink>* SinkInfo() const { return &sinks; }
  bool SupportsFormat(const std::string&, AEAudioFormat&);
};
#include "query.inc"
struct MockPlayer
{
  CActiveAESink sink;
  bool fallback = false;
  bool SupportsRaw(AEAudioFormat& f) { return sink.SupportsFormat("test", f); }
  bool UsesDtsCoreFallback() const { return fallback; }
};
static MockPlayer player;
struct CServiceBroker
{
  static MockPlayer* GetActiveAE() { return &player; }
};
struct CAudioSinkAE
{
  Info::DataType GetPassthroughStreamType(AVCodecID, int, int);
};
#include "route.inc"

Info::DataType Choose(
    unsigned rate, int profile, bool iec, bool hd, bool core, bool fallback, unsigned mask)
{
  CAudioSinkAE sink;
  auto& info = player.sink.sinks.at(0).m_deviceInfoList.at(0);
  info.m_wantsIECPassthrough = iec;
  player.fallback = fallback;
  info.m_streamTypes.clear();
  info.m_sampleRates.clear();
  if (hd)
    info.m_streamTypes = {Info::STREAM_TYPE_DTSHD_MA, Info::STREAM_TYPE_DTSHD};
  if (core)
    info.m_streamTypes.push_back(Info::STREAM_TYPE_DTSHD_CORE);
  if (mask & 1)
    info.m_sampleRates.push_back(44100);
  if (mask & 2)
    info.m_sampleRates.push_back(48000);
  if (mask & 4)
    info.m_sampleRates.push_back(176400);
  if (mask & 8)
    info.m_sampleRates.push_back(192000);
  return sink.GetPassthroughStreamType(AV_CODEC_ID_DTS, rate, profile);
}

bool End(CDVDAudioCodec* m_pAudioCodec, AVCodecID codec)
{
  CDVDStreamInfo m_streaminfo;
  m_streaminfo.codec = codec;
  bool onlyPrioMsgs = false;
#include "end.inc"
  return onlyPrioMsgs;
}
} // namespace RouteTest
