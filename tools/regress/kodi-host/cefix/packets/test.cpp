// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades

#include "cores/VideoPlayer/DVDCodecs/Audio/DVDAudioCodecPassthrough.h"
#include "cores/VideoPlayer/DVDCodecs/DVDCodecs.h"
#include "cores/VideoPlayer/DVDDemuxers/DVDDemuxUtils.h"
#include "cores/VideoPlayer/DVDMessageQueue.h"
#include "cores/VideoPlayer/SoundInSteps.h"
#include "DVDStreamInfo.h"
#include "utils/log.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

namespace
{
using namespace std::chrono_literals;
using Packet = std::shared_ptr<CDVDMsgDemuxerPacket>;
using Bytes = std::vector<uint8_t>;

Packet Message(const Bytes& bytes, double pts, bool drop = false)
{
  DemuxPacket* p = CDVDDemuxUtils::AllocateDemuxPacket(static_cast<int>(bytes.size()));
  p->iSize = static_cast<int>(bytes.size());
  std::copy(bytes.begin(), bytes.end(), p->pData);
  p->pts = pts;
  return std::make_shared<CDVDMsgDemuxerPacket>(p, drop);
}

TEST(AudioPacketQueue, LookingAheadNeitherConsumesNorReordersPackets)
{
  CDVDMessageQueue queue("audio");
  queue.Init();
  const auto a = Message({1}, 0);
  const auto b = Message({2, 3}, 1);
  ASSERT_EQ(MSGQ_OK, queue.Put(a));
  ASSERT_EQ(MSGQ_OK, queue.Put(b));
  auto pause = std::make_shared<CDVDMsg>(CDVDMsg::GENERAL_PAUSE);
  ASSERT_EQ(MSGQ_OK, queue.Put(pause, 1));
  Packet following = a;
  std::shared_ptr<CDVDMsg> current;
  int priority = 0;
  ASSERT_EQ(MSGQ_OK, queue.Get(current, 0ms, priority, &following));
  EXPECT_EQ(pause, current);
  EXPECT_EQ(1, priority);
  EXPECT_FALSE(following);
  EXPECT_EQ(3, queue.GetDataSize());
  priority = 0;
  ASSERT_EQ(MSGQ_OK, queue.Get(current, 0ms, priority, &following));
  EXPECT_EQ(a, current);
  EXPECT_EQ(b, following);
  EXPECT_EQ(1u, queue.GetPacketCount(CDVDMsg::DEMUXER_PACKET));
  EXPECT_EQ(2, queue.GetDataSize());
  ASSERT_EQ(MSGQ_OK, queue.PutBack(current));
  ASSERT_EQ(MSGQ_OK, queue.Get(current, 0ms, priority, &following));
  EXPECT_EQ(a, current);
  EXPECT_EQ(b, following);
  ASSERT_EQ(MSGQ_OK, queue.Get(current, 0ms, priority, &following));
  EXPECT_EQ(b, current);
  EXPECT_FALSE(following);
  EXPECT_TRUE(queue.IsEmpty());
  EXPECT_EQ(0, queue.GetDataSize());
  following = a;
  ASSERT_EQ(MSGQ_TIMEOUT, queue.Get(current, 0ms, priority, &following));
  EXPECT_FALSE(following);
  queue.Abort();
  following = b;
  EXPECT_EQ(MSGQ_ABORT, queue.Get(current, 0ms, priority, &following));
  EXPECT_FALSE(following);
}

TEST(AudioPacketQueue, ControlsDiscardsAndOtherStreamsBreakAdjacency)
{
  for (int k = 0; k < 8; ++k)
  {
    SCOPED_TRACE(k);
    CDVDMessageQueue queue("audio");
    queue.Init();
    const auto first = Message({1}, 0, k == 0);
    const auto second = Message({2}, 1, k == 1);
    auto* packet = second->GetPacket();
    if (k == 2)
      packet->iStreamId = 1;
    if (k == 3)
      packet->demuxerId = 2;
    if (k == 4)
      packet->iGroupId = 3;
    if (k == 5)
      packet->m_inputDropped = true;
    if (k == 6)
      first->GetPacket()->m_inputDropped = true;
    ASSERT_EQ(MSGQ_OK, queue.Put(first));
    if (k == 7)
    {
      ASSERT_EQ(MSGQ_OK, queue.Put(std::make_shared<CDVDMsg>(CDVDMsg::GENERAL_STREAMCHANGE)));
    }
    ASSERT_EQ(MSGQ_OK, queue.Put(second));
    Packet adjacent = first;
    std::shared_ptr<CDVDMsg> msg;
    int priority = 0;
    ASSERT_EQ(MSGQ_OK, queue.Get(msg, 0ms, priority, &adjacent));
    EXPECT_EQ(first, msg);
    EXPECT_FALSE(adjacent);
    EXPECT_EQ(1, queue.GetDataSize());
  }
}

// Parser input only. These headers describe 48 kHz E-AC-3, not encoded sound.
Bytes Unit(uint8_t sequence, unsigned int dependents, unsigned int blockCode = 3)
{
  Bytes data;
  for (unsigned int i = 0; i <= dependents; ++i)
  {
    const unsigned int n = i ? 256 + (i - 1) * 64 : 512;
    const size_t start = data.size();
    data.resize(start + n, 0);
    auto* frame = data.data() + start;
    frame[0] = 0x0b;
    frame[1] = 0x77;
    frame[2] = static_cast<uint8_t>((i ? 0x40 + (i - 1) * 8 : 0) | ((n / 2 - 1) >> 8));
    frame[3] = static_cast<uint8_t>(n / 2 - 1);
    frame[4] = static_cast<uint8_t>((blockCode << 4) | 15);
    frame[5] = 0x86;
    frame[6] = 0xc0;
    frame[16] = sequence;
  }
  return data;
}

class AudioPackets : public testing::Test
{
protected:
  CProcessInfo process;
  CDVDAudioCodecPassthrough codec{process, CAEStreamInfo::STREAM_TYPE_EAC3};
  CDVDMessageQueue queue{"audio"};

  void SetUp() override
  {
    queue.Init();
    CDVDStreamInfo stream;
    CDVDCodecOptions options;
    ASSERT_TRUE(codec.Open(stream, options));
  }

  void Feed()
  {
    std::shared_ptr<CDVDMsg> current;
    Packet following;
    int priority = 0;
    ASSERT_EQ(MSGQ_OK, queue.Get(current, 0ms, priority, &following));
    ASSERT_TRUE(current->IsType(CDVDMsg::DEMUXER_PACKET));
    codec.SetNextPacket(following ? following->GetPacket() : nullptr);
    ASSERT_TRUE(codec.AddData(*std::static_pointer_cast<CDVDMsgDemuxerPacket>(current)->GetPacket()));
  }

  void NoOutput()
  {
    DVDAudioFrame f{};
    codec.GetData(f);
    ASSERT_EQ(0u, f.nb_frames);
  }

  void ExpectBurst(const Bytes& data, double pts)
  {
    DVDAudioFrame f{};
    codec.GetData(f);
    ASSERT_EQ(data.size(), f.nb_frames);
    EXPECT_EQ(data.size(), f.format.m_streamInfo.m_frameSize);
    EXPECT_EQ(pts, f.pts);
    EXPECT_EQ(32000.0, f.duration);
    ASSERT_TRUE(f.passthrough);
    ASSERT_EQ(CAEStreamInfo::STREAM_TYPE_EAC3, f.format.m_streamInfo.m_type);
    EXPECT_TRUE(std::equal(data.begin(), data.end(), f.data[0]));
    CAEBitstreamPacker packer;
    packer.Pack(f.format.m_streamInfo, f.data[0], f.nb_frames);
    ASSERT_EQ(24576u, packer.GetSize());
    const auto* wire = packer.GetBuffer();
    EXPECT_EQ(0x15, wire[4] & 0x1f);
    EXPECT_EQ(data.size(), static_cast<unsigned int>(wire[6] | (wire[7] << 8)));
    for (size_t i = 0; i < data.size(); ++i)
      ASSERT_EQ(data[i], wire[8 + (i ^ 1)]) << i;
    EXPECT_TRUE(std::all_of(wire + 8 + data.size(), wire + packer.GetSize(),
                            [](uint8_t byte) { return byte == 0; }));
  }

  void FreshShortBurst()
  {
    const auto first = Unit(2, 1, 2);
    const auto last = Unit(3, 1, 2);
    ASSERT_EQ(MSGQ_OK, queue.Put(Message(first, 96000)));
    ASSERT_NO_FATAL_FAILURE(Feed());
    ASSERT_NO_FATAL_FAILURE(NoOutput());
    ASSERT_EQ(MSGQ_OK, queue.Put(Message(last, 112000)));
    ASSERT_NO_FATAL_FAILURE(Feed());
    auto burst = first;
    burst.insert(burst.end(), last.begin(), last.end());
    ASSERT_NO_FATAL_FAILURE(ExpectBurst(burst, 96000));
    ASSERT_NO_FATAL_FAILURE(NoOutput());
  }
};

TEST_F(AudioPackets, AFragmentDoesNotDateTheNextUnit)
{
  const auto first = Unit(1, 2);
  const auto second = Unit(2, 1);
  for (const int cut : {1, 512, 520, 767, 768, 769, 775, 776, 1087})
  {
    SCOPED_TRACE(cut);
    codec.Reset();
    ASSERT_EQ(MSGQ_OK, queue.Put(Message(Bytes(first.begin(), first.begin() + cut), 1000000)));
    ASSERT_EQ(MSGQ_OK, queue.Put(Message(Bytes(first.begin() + cut, first.end()), 1016000)));
    ASSERT_EQ(MSGQ_OK, queue.Put(Message(second, 1032000)));
    ASSERT_NO_FATAL_FAILURE(Feed());
    ASSERT_NO_FATAL_FAILURE(NoOutput());
    ASSERT_NO_FATAL_FAILURE(Feed());
    ASSERT_NO_FATAL_FAILURE(ExpectBurst(first, 1000000));
    ASSERT_NO_FATAL_FAILURE(NoOutput());
    ASSERT_NO_FATAL_FAILURE(Feed());
    ASSERT_NO_FATAL_FAILURE(ExpectBurst(second, 1032000));
    EXPECT_TRUE(queue.IsEmpty());
  }
}

TEST_F(AudioPackets, ASeekDiscardsPartialAudioAndKeepsTheFirstCompleteUnit)
{
  const auto good = Unit(2, 1);
  const auto incomplete = Unit(1, 2);
  for (unsigned int cut = 1; cut < incomplete.size(); ++cut)
  {
    SCOPED_TRACE(cut);
    ASSERT_EQ(MSGQ_OK, queue.Put(Message(Bytes(incomplete.begin(), incomplete.begin() + cut), 500)));
    ASSERT_EQ(MSGQ_OK, queue.Put(Message(Bytes(incomplete.begin() + cut, incomplete.end()), 750)));
    ASSERT_NO_FATAL_FAILURE(Feed());
    ASSERT_NO_FATAL_FAILURE(NoOutput());
    queue.Flush();
    codec.Reset();
    ASSERT_EQ(MSGQ_OK, queue.Put(Message(Bytes(incomplete.begin() + 512, incomplete.end()), 16000)));
    ASSERT_EQ(MSGQ_OK, queue.Put(Message(good, 32000)));
    ASSERT_NO_FATAL_FAILURE(Feed());
    ASSERT_NO_FATAL_FAILURE(NoOutput());
    ASSERT_NO_FATAL_FAILURE(Feed());
    ASSERT_NO_FATAL_FAILURE(ExpectBurst(good, 32000));
    ASSERT_EQ(0, codec.GetBufferSize());
  }
}

TEST_F(AudioPackets, EachUnitRetainsItsTimeAcrossAnAdjacentSplitHeader)
{
  const auto one = Unit(11, 1);
  const auto two = Unit(12, 1);
  for (int cut = 1; cut < 6; ++cut)
  {
    SCOPED_TRACE(cut);
    codec.Reset();
    ASSERT_EQ(MSGQ_OK, queue.Put(Message(one, 1000000)));
    ASSERT_EQ(MSGQ_OK, queue.Put(Message(Bytes(two.begin(), two.begin() + cut), 1032000)));
    ASSERT_EQ(MSGQ_OK, queue.Put(Message(Bytes(two.begin() + cut, two.end()), 1048000)));
    ASSERT_NO_FATAL_FAILURE(Feed());
    ASSERT_NO_FATAL_FAILURE(NoOutput());
    ASSERT_NO_FATAL_FAILURE(Feed());
    ASSERT_NO_FATAL_FAILURE(NoOutput());
    ASSERT_NO_FATAL_FAILURE(Feed());
    ASSERT_NO_FATAL_FAILURE(ExpectBurst(one, 1000000));
    ASSERT_NO_FATAL_FAILURE(ExpectBurst(two, 1032000));
    ASSERT_NO_FATAL_FAILURE(NoOutput());
    EXPECT_TRUE(queue.IsEmpty());
  }
}

TEST_F(AudioPackets, PausingIsNotTheEndOfInput)
{
  auto last = Unit(3, 0);
  ASSERT_EQ(MSGQ_OK, queue.Put(Message(last, 64000)));
  ASSERT_NO_FATAL_FAILURE(Feed());
  ASSERT_NO_FATAL_FAILURE(NoOutput());
  ASSERT_NO_FATAL_FAILURE(NoOutput());
  EXPECT_EQ(512, codec.GetBufferSize());
  codec.EndOfStream();
  ASSERT_NO_FATAL_FAILURE(ExpectBurst(last, 64000));
  ASSERT_NO_FATAL_FAILURE(NoOutput());
  codec.EndOfStream();
  ASSERT_NO_FATAL_FAILURE(NoOutput());
  last.pop_back();
  codec.Reset();
  ASSERT_EQ(MSGQ_OK, queue.Put(Message(last, 96000)));
  ASSERT_NO_FATAL_FAILURE(Feed());
  codec.EndOfStream();
  ASSERT_NO_FATAL_FAILURE(NoOutput());
}

TEST_F(AudioPackets, ANewPacketCannotOverwritePendingOutput)
{
  // One syncframe beyond the parser buffer. A priority message interrupts
  // the drain after the first output and the player offers another packet.
  constexpr unsigned int count = MAX_IEC61937_PACKET / 512 + 1;
  Bytes data;
  for (unsigned int i = 0; i < count; ++i)
  {
    const auto unit = Unit(static_cast<uint8_t>(i), 0);
    data.insert(data.end(), unit.begin(), unit.end());
  }
  const auto last = Unit(static_cast<uint8_t>(count), 0);
  ASSERT_EQ(MSGQ_OK, queue.Put(Message(data, 1000000)));
  ASSERT_EQ(MSGQ_OK, queue.Put(Message(last, 1000000 + count * 32000)));
  ASSERT_NO_FATAL_FAILURE(Feed());
  ASSERT_NO_FATAL_FAILURE(ExpectBurst(Unit(0, 0), 1000000));
  std::shared_ptr<CDVDMsg> next;
  ASSERT_EQ(MSGQ_OK, queue.Get(next, 0ms));
  codec.SetNextPacket(nullptr);
  ASSERT_FALSE(codec.AddData(*std::static_pointer_cast<CDVDMsgDemuxerPacket>(next)->GetPacket()));
  ASSERT_EQ(MSGQ_OK, queue.PutBack(next));
  for (unsigned int i = 1; i < count; ++i)
    ASSERT_NO_FATAL_FAILURE(ExpectBurst(Unit(static_cast<uint8_t>(i), 0), DVD_NOPTS_VALUE));
  ASSERT_NO_FATAL_FAILURE(NoOutput());
  ASSERT_NO_FATAL_FAILURE(Feed());
  codec.EndOfStream();
  ASSERT_NO_FATAL_FAILURE(ExpectBurst(last, 1000000 + count * 32000));
  ASSERT_NO_FATAL_FAILURE(NoOutput());
  EXPECT_EQ(0, codec.GetBufferSize());
  EXPECT_TRUE(queue.IsEmpty());
}

TEST_F(AudioPackets, CoalescedPacketsKeepEveryBurstAndDateOnlyTheFirst)
{
  for (unsigned int code = 0; code < 4; ++code)
  {
    SCOPED_TRACE(code);
    constexpr unsigned int unitsPerBurst[]{6, 3, 2, 1};
    Bytes data;
    std::vector<Bytes> expected;
    for (int i = 0; i < 6; ++i)
    {
      if (i % unitsPerBurst[code] == 0)
        expected.emplace_back();
      const auto unit = Unit(static_cast<uint8_t>(i), 2, code);
      expected.back().insert(expected.back().end(), unit.begin(), unit.end());
      data.insert(data.end(), unit.begin(), unit.end());
    }
    codec.Reset();
    ASSERT_EQ(MSGQ_OK, queue.Put(Message(data, 75000)));
    ASSERT_NO_FATAL_FAILURE(Feed());
    for (size_t i = 0; i < expected.size(); ++i)
      ASSERT_NO_FATAL_FAILURE(ExpectBurst(expected[i], i ? DVD_NOPTS_VALUE : 75000));
    ASSERT_NO_FATAL_FAILURE(NoOutput());
    EXPECT_EQ(0, codec.GetBufferSize());
  }
}

// The clock and tempo range are test inputs. Queue selection and EOF delivery
// come directly from the player, including its decision to interrupt a drain.
struct AudioRead
{
  explicit AudioRead(CDVDMessageQueue& queue, CDVDAudioCodec* codec = nullptr)
    : m_messageQueue(queue), m_pAudioCodec(codec)
  {
    m_streaminfo.codec = AV_CODEC_ID_EAC3;
  }

  struct IDVDStreamPlayer
  {
    enum State
    {
      SYNC_STARTING,
      SYNC_WAITSYNC,
      SYNC_INSYNC
    };
  };
  struct Clock
  {
    double GetClock() const { return 1000000.0; }
  } clock;
  struct Process
  {
    bool IsTempoAllowed(float speed) const { return speed == 1.0f || speed == 1.1f; }
    bool IsFrameAdvance() const { return frameAdvance; }
    bool frameAdvance{false};
  } m_processInfo;
  CSoundInSteps m_steps;
  CDVDMessageQueue& m_messageQueue;
  CDVDAudioCodec* m_pAudioCodec;
  CDVDStreamInfo m_streaminfo;
  IDVDStreamPlayer::State m_syncState{IDVDStreamPlayer::SYNC_INSYNC};
  Clock* m_pClock{&clock};
  double m_audioClock{2000000.0};
  int m_speed{DVD_PLAYSPEED_NORMAL};
  bool m_paused{false};
  bool onlyPrioMsgs{false};
  int lastPriority{-1};
  std::shared_ptr<CDVDMsg> pMsg;

  bool Discarded(bool bPacketDrop, bool eac3 = true)
  {
#include "packet-drop.inc"
    return bPacketDrop || skipAudio;
  }

  // Run the player's guard with the same message object and queue as Read.
  bool CanChange(DVDAudioFrame& audioframe)
  {
    const int currentSpeed = m_speed;
    const bool playable =
        m_processInfo.IsTempoAllowed(static_cast<float>(currentSpeed) / DVD_PLAYSPEED_NORMAL);
    do
    {
#include "packet-change.inc"
      return true;
    } while (false);
    return false;
  }

  MsgQueueReturnCode Read()
  {
    pMsg.reset();
    auto timeout = 0ms;
#include "packet-selection.inc"
    lastPriority = priority;
    if (ret == MSGQ_OK && pMsg->IsType(CDVDMsg::GENERAL_EOF))
#include "packet-end.inc"
    return ret;
  }
};

TEST(AudioPacketQueue, ResumeFinishesTheOldFrameBeforeTheChange)
{
  for (const int speed : {1000, 1100, -1000, 2000})
  {
    for (const bool raw : {false, true})
    {
      SCOPED_TRACE(testing::Message() << speed << "/" << raw);
      CDVDMessageQueue queue("audio");
      queue.Init();
      AudioRead player(queue);
      const auto change = std::make_shared<CDVDMsg>(CDVDMsg::GENERAL_STREAMCHANGE);
      const auto packet = Message({1, 2}, 0);
      ASSERT_EQ(MSGQ_OK, queue.Put(change));
      ASSERT_EQ(MSGQ_OK, queue.Put(packet));

      // After a timeout in pause the priority-only turn has expired.
      ASSERT_EQ(MSGQ_OK, player.Read());
      ASSERT_EQ(change, player.pMsg);
      player.m_speed = speed;
      DVDAudioFrame frame{};
      frame.passthrough = raw;
      frame.nb_frames = raw ? 61440 : 32768;
      frame.framesOut = raw ? 0 : 19200;
      if (speed < 0 || speed == 2000)
      {
        ASSERT_TRUE(player.CanChange(frame));
        EXPECT_EQ(0u, frame.nb_frames);
        EXPECT_FALSE(player.onlyPrioMsgs);
      }
      else
      {
        ASSERT_FALSE(player.CanChange(frame));
        ASSERT_TRUE(player.onlyPrioMsgs);
        EXPECT_EQ(raw ? 61440u : 32768u, frame.nb_frames);
        EXPECT_EQ(raw ? 0u : 19200u, frame.framesOut);
        EXPECT_EQ(2, queue.GetDataSize());

        // A control can still get through. A seek removes packets, not
        // the deferred change. Otherwise the first new packet stays last.
        const bool seek = speed == 1100;
        if (seek)
          queue.Flush();
        auto control = std::make_shared<CDVDMsg>(seek ? CDVDMsg::GENERAL_FLUSH
                                                     : CDVDMsg::PLAYER_REQUEST_STATE);
        ASSERT_EQ(MSGQ_OK, queue.Put(control, 1));
        ASSERT_EQ(MSGQ_OK, player.Read());
        ASSERT_EQ(control, player.pMsg);
        if (seek)
          frame.nb_frames = 0;
        else
          frame.framesOut = frame.nb_frames;
        player.onlyPrioMsgs = false;
        ASSERT_EQ(MSGQ_OK, player.Read());
        ASSERT_EQ(change, player.pMsg);
        EXPECT_TRUE(player.CanChange(frame));
        if (seek)
        {
          EXPECT_TRUE(queue.IsEmpty());
          continue;
        }
      }
      player.m_speed = DVD_PLAYSPEED_NORMAL;
      ASSERT_EQ(MSGQ_OK, player.Read());
      EXPECT_EQ(packet, player.pMsg);
      EXPECT_TRUE(queue.IsEmpty());
    }
  }
}

TEST_F(AudioPackets, ShortFramesKeepLateDependentsAcrossAPause)
{
  constexpr unsigned int perBurst[]{6, 3, 2};
  for (unsigned int code = 0; code < 3; ++code)
  {
    for (unsigned int split = 0; split + 1 < perBurst[code]; ++split)
    {
      for (unsigned int cut : {768, 1088, 1472})
      {
        SCOPED_TRACE(testing::Message() << code << "/" << split << "/" << cut);
        codec.Reset();
        Bytes burst;
        for (unsigned int i = 0; i < perBurst[code]; ++i)
        {
          const auto unit = Unit(i, 4, code);
          burst.insert(burst.end(), unit.begin(), unit.end());
          const double pts = 64000 + i * 32000.0 / perBurst[code];
          if (i == split)
          {
            // Only the first part is available when the queue runs dry.
            ASSERT_EQ(MSGQ_OK, queue.Put(Message(Bytes(unit.begin(), unit.begin() + cut), pts)));
            ASSERT_NO_FATAL_FAILURE(Feed());
            ASSERT_NO_FATAL_FAILURE(NoOutput());
            ASSERT_TRUE(queue.IsEmpty());
            ASSERT_EQ(MSGQ_OK, queue.Put(Message(Bytes(unit.begin() + cut, unit.end()), pts + 1)));
            AudioRead player(queue, &codec);
            player.m_paused = true;
            ASSERT_EQ(MSGQ_TIMEOUT, player.Read());
            ASSERT_NO_FATAL_FAILURE(NoOutput());
          }
          else
          {
            ASSERT_EQ(MSGQ_OK, queue.Put(Message(unit, pts)));
          }
          ASSERT_NO_FATAL_FAILURE(Feed());
          if (i + 1 < perBurst[code])
          {
            ASSERT_NO_FATAL_FAILURE(NoOutput());
          }
        }
        ASSERT_NO_FATAL_FAILURE(ExpectBurst(burst, 64000));
        ASSERT_NO_FATAL_FAILURE(NoOutput());
        EXPECT_EQ(0, codec.GetBufferSize());
      }
    }
  }
}

TEST_F(AudioPackets, ASeekSeparatesShortFramesFromTheNextBurst)
{
  const auto before = Unit(1, 2, 2);
  ASSERT_EQ(MSGQ_OK, queue.Put(Message(Bytes(before.begin(), before.begin() + 768), 32000)));
  ASSERT_NO_FATAL_FAILURE(Feed());
  ASSERT_NO_FATAL_FAILURE(NoOutput());
  codec.Reset();
  ASSERT_EQ(MSGQ_OK, queue.Put(Message(Bytes(before.begin() + 768, before.end()), 33000)));
  ASSERT_NO_FATAL_FAILURE(Feed());
  ASSERT_NO_FATAL_FAILURE(NoOutput());
  ASSERT_NO_FATAL_FAILURE(FreshShortBurst());
}

TEST_F(AudioPackets, ACompleteBurstNeedsNeitherLookaheadNorEndOfInput)
{
  constexpr unsigned int perBurst[]{6, 3, 2, 1};
  for (unsigned int code = 0; code < 4; ++code)
  {
    SCOPED_TRACE(code);
    codec.Reset();
    for (unsigned int dep : {1, 2, 1})
    {
      Bytes burst;
      for (unsigned int i = 0; i < perBurst[code]; ++i)
      {
        const auto unit = Unit(i, dep, code);
        burst.insert(burst.end(), unit.begin(), unit.end());
        ASSERT_EQ(MSGQ_OK, queue.Put(Message(unit, 32000 + i * 32000.0 / perBurst[code])));
        ASSERT_NO_FATAL_FAILURE(Feed());
        if (i + 1 < perBurst[code])
        {
          ASSERT_NO_FATAL_FAILURE(NoOutput());
        }
      }
      ASSERT_NO_FATAL_FAILURE(ExpectBurst(burst, 32000));
      ASSERT_NO_FATAL_FAILURE(NoOutput());
      EXPECT_EQ(0, codec.GetBufferSize());
    }
  }

  // A six-block unit between two short ones starts a new set.
  codec.Reset();
  ASSERT_EQ(MSGQ_OK, queue.Put(Message(Unit(1, 1, 2), 32000)));
  ASSERT_NO_FATAL_FAILURE(Feed());
  ASSERT_NO_FATAL_FAILURE(NoOutput());
  const auto whole = Unit(4, 1);
  ASSERT_EQ(MSGQ_OK, queue.Put(Message(whole, 64000)));
  ASSERT_NO_FATAL_FAILURE(Feed());
  ASSERT_NO_FATAL_FAILURE(ExpectBurst(whole, 64000));
  ASSERT_NO_FATAL_FAILURE(FreshShortBurst());
}

TEST_F(AudioPackets, AnExplicitEndDiscardsATrailingShortUnit)
{
  const auto unit = Unit(1, 2, 2);
  for (int prefix : {0, 1, 5, 8, 46})
  {
    SCOPED_TRACE(prefix);
    codec.Reset();
    ASSERT_EQ(MSGQ_OK, queue.Put(Message(Bytes(unit.begin(), unit.begin() + 768), 16000)));
    ASSERT_NO_FATAL_FAILURE(Feed());
    ASSERT_NO_FATAL_FAILURE(NoOutput());
    if (prefix)
    {
      const Bytes partial(unit.begin() + 768, unit.begin() + 768 + prefix);
      ASSERT_EQ(MSGQ_OK, queue.Put(Message(partial, 16100)));
      ASSERT_NO_FATAL_FAILURE(Feed());
      ASSERT_NO_FATAL_FAILURE(NoOutput());
    }
    codec.EndOfStream();
    ASSERT_NO_FATAL_FAILURE(NoOutput());
    ASSERT_EQ(0, codec.GetBufferSize());
    ASSERT_NO_FATAL_FAILURE(FreshShortBurst());
  }
}

TEST_F(AudioPackets, AShortUnitCannotExtendAcrossADiscontinuity)
{
  const auto unit = Unit(1, 2, 2);
  for (int change = 0; change < 4; ++change)
  {
    for (int prefix : {0, 1, 5, 8, 46})
    {
      SCOPED_TRACE(testing::Message() << change << "/" << prefix);
      codec.Reset();
      const auto head = Message(Bytes(unit.begin(), unit.begin() + 768), 32000);
      auto tag = [change](const Packet& p)
      {
        if (change == 0)
          p->GetPacket()->iGroupId = 7;
        if (change == 1)
          p->GetPacket()->iStreamId = 3;
        if (change == 2)
          p->GetPacket()->demuxerId = 0x100000003;
      };
      tag(head);
      ASSERT_EQ(MSGQ_OK, queue.Put(head));
      ASSERT_NO_FATAL_FAILURE(Feed());
      ASSERT_NO_FATAL_FAILURE(NoOutput());
      if (prefix)
      {
        auto cut = Message(Bytes(unit.begin() + 768, unit.begin() + 768 + prefix), 32100);
        tag(cut);
        ASSERT_EQ(MSGQ_OK, queue.Put(cut));
        ASSERT_NO_FATAL_FAILURE(Feed());
        ASSERT_NO_FATAL_FAILURE(NoOutput());
      }
      if (change == 3)
      {
        DemuxPacket gap;
        gap.m_inputDropped = true;
        ASSERT_TRUE(codec.AddData(gap));
      }
      ASSERT_EQ(MSGQ_OK, queue.Put(Message(Bytes(unit.begin() + 768 + prefix, unit.end()), 33000)));
      ASSERT_NO_FATAL_FAILURE(Feed());
      ASSERT_NO_FATAL_FAILURE(NoOutput());
      ASSERT_NO_FATAL_FAILURE(FreshShortBurst());
    }
  }
}

TEST_F(AudioPackets, ThePlayerBreaksShortUnitsOnlyForSkippedPackets)
{
  const auto unit = Unit(1, 2, 2);
  for (int reason = 0; reason < 4; ++reason)
  {
    SCOPED_TRACE(reason);
    codec.Reset();
    ASSERT_EQ(MSGQ_OK, queue.Put(Message(Bytes(unit.begin(), unit.begin() + 768), 32000)));
    ASSERT_NO_FATAL_FAILURE(Feed());
    ASSERT_NO_FATAL_FAILURE(NoOutput());
    AudioRead player(queue, &codec);
    if (reason == 1)
      player.m_speed = 2 * DVD_PLAYSPEED_NORMAL;
    ASSERT_EQ(reason != 2, player.Discarded(reason == 0 || reason == 3, reason != 3));
    ASSERT_EQ(MSGQ_OK, queue.Put(Message(Bytes(unit.begin() + 768, unit.end()), 32100)));
    ASSERT_NO_FATAL_FAILURE(Feed());
    ASSERT_NO_FATAL_FAILURE(NoOutput());
    if (reason < 2)
    {
      ASSERT_NO_FATAL_FAILURE(FreshShortBurst());
    }
    else
    {
      const auto end = Unit(3, 1, 2);
      ASSERT_EQ(MSGQ_OK, queue.Put(Message(end, 48000)));
      ASSERT_NO_FATAL_FAILURE(Feed());
      auto expected = unit;
      expected.insert(expected.end(), end.begin(), end.end());
      ASSERT_NO_FATAL_FAILURE(ExpectBurst(expected, 32000));
      ASSERT_NO_FATAL_FAILURE(NoOutput());
    }
  }
}

TEST_F(AudioPackets, RetryingATailAfterDrainingKeepsOneCopy)
{
  const auto full = Unit(5, 1);
  const auto shortUnit = Unit(6, 2, 2);
  const auto end = Unit(7, 1, 2);
  auto joined = full;
  joined.insert(joined.end(), shortUnit.begin(), shortUnit.begin() + 768);
  const auto head = Message(joined, 32000);
  const auto tail = Message(Bytes(shortUnit.begin() + 768, shortUnit.end()), 64500);
  const auto last = Message(end, 80000);
  for (const auto& part : {head, tail, last})
    part->GetPacket()->iGroupId = 42;
  ASSERT_EQ(MSGQ_OK, queue.Put(head));
  ASSERT_NO_FATAL_FAILURE(Feed());
  ASSERT_FALSE(codec.AddData(*tail->GetPacket()));
  DemuxPacket gap;
  gap.m_inputDropped = true;
  ASSERT_FALSE(codec.AddData(gap));
  ASSERT_NO_FATAL_FAILURE(ExpectBurst(full, 32000));
  ASSERT_NO_FATAL_FAILURE(NoOutput());
  ASSERT_NO_FATAL_FAILURE(NoOutput());
  ASSERT_TRUE(codec.AddData(*tail->GetPacket()));
  ASSERT_NO_FATAL_FAILURE(NoOutput());
  ASSERT_TRUE(codec.AddData(*last->GetPacket()));
  auto expected = shortUnit;
  expected.insert(expected.end(), end.begin(), end.end());
  ASSERT_NO_FATAL_FAILURE(ExpectBurst(expected, 64000));
  ASSERT_NO_FATAL_FAILURE(NoOutput());
}

TEST_F(AudioPackets, RawLayoutFollowsTheChannelCountAfterAReset)
{
  constexpr unsigned int flags[]{4, 15, 2, 4};
  constexpr unsigned int expected[]{2, 6, 1, 2};
  for (int step = 0; step < 4; ++step)
  {
    SCOPED_TRACE(step);
    codec.Reset();
    for (int i = 0; i < 2; ++i)
    {
      auto unit = Unit(i, 1);
      unit[4] = unit[512 + 4] = static_cast<uint8_t>(0x30 | flags[step]);
      ASSERT_EQ(MSGQ_OK, queue.Put(Message(unit, i * 32000)));
      ASSERT_NO_FATAL_FAILURE(Feed());
      ASSERT_NO_FATAL_FAILURE(ExpectBurst(unit, i * 32000));
      const auto format = codec.GetFormat();
      ASSERT_EQ(expected[step], format.m_streamInfo.m_channels);
      ASSERT_EQ(expected[step], format.m_channelLayout.Count());
      for (unsigned int channel = 0; channel < expected[step]; ++channel)
        EXPECT_EQ(AE_CH_RAW, format.m_channelLayout[channel]);
    }
  }
}

TEST_F(AudioPackets, AShortSetCannotCrossSources)
{
  constexpr unsigned int perBurst[]{6, 3, 2};
  for (unsigned int code = 0; code < 3; ++code)
  {
    for (unsigned int frames = 1; frames < perBurst[code]; ++frames)
    {
      for (int prefix : {0, 1, 5, 8, 511})
      {
        SCOPED_TRACE(testing::Message() << code << "/" << frames << "/" << prefix);
        codec.Reset();
        Bytes old;
        for (unsigned int i = 0; i < frames; ++i)
        {
          const auto frame = Unit(i, 1, code);
          old.insert(old.end(), frame.begin(), frame.end());
        }
        auto next = Unit(8, 1, code);
        old.insert(old.end(), next.begin(), next.begin() + prefix);
        const auto packet = Message(old, 32000);
        const auto hint = Message(next, 48000);
        packet->GetPacket()->iGroupId = hint->GetPacket()->iGroupId = 7;
        codec.SetNextPacket(prefix ? nullptr : hint->GetPacket());
        ASSERT_TRUE(codec.AddData(*packet->GetPacket()));
        ASSERT_NO_FATAL_FAILURE(NoOutput());

        Bytes expected;
        for (unsigned int i = 0; i < perBurst[code]; ++i)
        {
          const auto frame = Unit(11 + i, 1, code);
          expected.insert(expected.end(), frame.begin(), frame.end());
          ASSERT_EQ(MSGQ_OK, queue.Put(Message(frame, 96000 + i * 32000.0 / perBurst[code])));
          ASSERT_NO_FATAL_FAILURE(Feed());
          if (i + 1 < perBurst[code])
          {
            ASSERT_NO_FATAL_FAILURE(NoOutput());
          }
        }
        ASSERT_NO_FATAL_FAILURE(ExpectBurst(expected, 96000));
        ASSERT_NO_FATAL_FAILURE(NoOutput());
      }
    }
  }
}

TEST_F(AudioPackets, ASourceChangeDrainsTheLastIndependentBeforeRetrying)
{
  constexpr unsigned int perBurst[]{6, 3, 2, 1};
  for (unsigned int code = 0; code < 4; ++code)
  {
    SCOPED_TRACE(code);
    codec.Reset();
    Bytes old;
    for (unsigned int i = 0; i < perBurst[code]; ++i)
    {
      const auto frame = Unit(i, i + 1 == perBurst[code] ? 0 : 1, code);
      old.insert(old.end(), frame.begin(), frame.end());
    }
    const auto before = Message(old, 32000);
    before->GetPacket()->iStreamId = 6;
    ASSERT_EQ(MSGQ_OK, queue.Put(before));
    ASSERT_NO_FATAL_FAILURE(Feed());
    ASSERT_NO_FATAL_FAILURE(NoOutput());

    // The following header is a hint for the new stream only.
    const auto next = Unit(21, 2);
    const auto head = Message(Bytes(next.begin(), next.begin() + 768), 96000);
    const auto tail = Message(Bytes(next.begin() + 768, next.end()), 96100);
    codec.SetNextPacket(tail->GetPacket());
    ASSERT_FALSE(codec.AddData(*head->GetPacket()));
    ASSERT_FALSE(codec.AddData(*head->GetPacket()));
    ASSERT_NO_FATAL_FAILURE(ExpectBurst(old, 32000));
    ASSERT_NO_FATAL_FAILURE(NoOutput());
    ASSERT_TRUE(codec.AddData(*head->GetPacket()));
    ASSERT_NO_FATAL_FAILURE(NoOutput());
    codec.SetNextPacket(nullptr);
    ASSERT_TRUE(codec.AddData(*tail->GetPacket()));
    ASSERT_NO_FATAL_FAILURE(ExpectBurst(next, 96000));
    ASSERT_NO_FATAL_FAILURE(NoOutput());
  }
}

TEST_F(AudioPackets, PriorityControlsKeepTheLastBurstAheadOfTheBarrier)
{
  for (int controls : {0, 1, 3})
  {
    SCOPED_TRACE(controls);
    codec.Reset();
    const auto last = Unit(15, 0);
    ASSERT_EQ(MSGQ_OK, queue.Put(Message(last, 1000000)));
    ASSERT_NO_FATAL_FAILURE(Feed());
    ASSERT_NO_FATAL_FAILURE(NoOutput());
    ASSERT_EQ(MSGQ_OK, queue.Put(std::make_shared<CDVDMsg>(CDVDMsg::GENERAL_EOF)));
    auto barrier = std::make_shared<CDVDMsgGeneralSynchronize>(1s, SYNCSOURCE_ANY);
    ASSERT_EQ(MSGQ_OK, queue.Put(barrier));

    AudioRead player(queue, &codec);
    bool end = false;
    bool output = false;
    bool done = false;
    int seen = 0;
    for (int step = 0; step < 8; ++step)
    {
      const auto ret = player.Read();
      const auto& pMsg = player.pMsg;
      if (ret == MSGQ_TIMEOUT)
      {
        ASSERT_TRUE(end);
        ASSERT_EQ(controls, seen);
        ASSERT_FALSE(player.onlyPrioMsgs);
        ASSERT_EQ(1u, queue.GetPacketCount(CDVDMsg::GENERAL_SYNCHRONIZE));
        if (!output)
        {
          ASSERT_NO_FATAL_FAILURE(ExpectBurst(last, 1000000));
          output = true;
          player.onlyPrioMsgs = true;
          continue;
        }
        ASSERT_NO_FATAL_FAILURE(NoOutput());
        continue;
      }

      ASSERT_EQ(MSGQ_OK, ret);
      ASSERT_TRUE(pMsg);
      if (pMsg->IsType(CDVDMsg::GENERAL_EOF))
      {
        ASSERT_TRUE(player.onlyPrioMsgs);
        end = true;
        if (controls >= 1)
        {
          ASSERT_EQ(MSGQ_OK, queue.Put(std::make_shared<CDVDMsg>(CDVDMsg::PLAYER_DISPLAY_RESET), 1));
        }
        if (controls == 3)
        {
          ASSERT_EQ(MSGQ_OK,
                    queue.Put(std::make_shared<CDVDMsgBool>(CDVDMsg::GENERAL_PAUSE, false), 1));
          ASSERT_EQ(MSGQ_OK, queue.Put(std::make_shared<CDVDMsg>(CDVDMsg::PLAYER_REQUEST_STATE), 1));
        }
      }
      else if (pMsg == barrier)
      {
        ASSERT_TRUE(output);
        ASSERT_EQ(controls, seen);
        done = true;
        break;
      }
      else
      {
        ASSERT_EQ(1, player.lastPriority);
        ++seen;
      }
    }
    ASSERT_TRUE(done);
    ASSERT_TRUE(queue.IsEmpty());
  }
}

// Always release the second thread, including on a failed assertion.
struct Closing
{
  explicit Closing(CDVDMessageQueue& queue) : q(queue), waiter([this] {
    q.WaitUntilEmpty();
    done.set_value();
  })
  {
  }
  ~Closing()
  {
    q.Abort();
    waiter.join();
  }
  bool Ready() const
  {
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (q.GetPacketCount(CDVDMsg::GENERAL_SYNCHRONIZE) == 0)
    {
      if (std::chrono::steady_clock::now() >= deadline)
        return false;
      std::this_thread::yield();
    }
    return true;
  }
  CDVDMessageQueue& q;
  std::promise<void> done;
  std::thread waiter;
};

TEST(AudioPacketQueue, ClosingHonorsResumeOrCancelsBlockedOutput)
{
  enum class State
  {
    STOP, PAUSE, FAST, REWIND, DISPLAY_LOST, WAIT_SYNC, RESUME, FLUSH, PLAY
  };
  for (auto state : {State::STOP, State::PAUSE, State::FAST, State::REWIND, State::DISPLAY_LOST,
                     State::WAIT_SYNC, State::RESUME, State::FLUSH, State::PLAY})
  {
    SCOPED_TRACE(static_cast<int>(state));
    CDVDMessageQueue queue("audio");
    queue.Init();
    AudioRead player(queue);
    player.m_paused = state == State::DISPLAY_LOST || state == State::RESUME;
    if (state == State::WAIT_SYNC)
      player.m_syncState = AudioRead::IDVDStreamPlayer::SYNC_WAITSYNC;
    if (state == State::PAUSE)
      player.m_speed = DVD_PLAYSPEED_PAUSE;
    if (state == State::FAST)
      player.m_speed = 4 * DVD_PLAYSPEED_NORMAL;
    if (state == State::REWIND)
      player.m_speed = -DVD_PLAYSPEED_NORMAL;
    if (state == State::PLAY)
      player.m_speed = 1100;
    // A pause in the middle of playback must never cancel the queue.
    ASSERT_EQ(MSGQ_TIMEOUT, player.Read());
    ASSERT_FALSE(queue.ReceivedAbortRequest());
    Closing closing(queue);
    ASSERT_TRUE(closing.Ready());

    if (state == State::STOP)
    {
      ASSERT_EQ(MSGQ_OK, player.Read());
      ASSERT_TRUE(player.pMsg->IsType(CDVDMsg::GENERAL_SYNCHRONIZE));
      queue.Abort();
      // Check the actual signal without relying on the speed of this machine.
      EXPECT_TRUE(std::static_pointer_cast<CDVDMsgGeneralSynchronize>(player.pMsg)->Wait(0ms, 0));
    }
    else if (state == State::RESUME || state == State::FLUSH || state == State::PLAY)
    {
      if (state != State::PLAY)
      {
        const auto type = state == State::RESUME ? CDVDMsg::GENERAL_PAUSE : CDVDMsg::GENERAL_FLUSH;
        if (state == State::FLUSH)
          queue.Flush();
        ASSERT_EQ(MSGQ_OK, queue.Put(std::make_shared<CDVDMsgBool>(type, false), 1));
        ASSERT_EQ(MSGQ_OK, player.Read());
        ASSERT_TRUE(player.pMsg->IsType(type));
        player.m_paused = false;
      }
      ASSERT_EQ(MSGQ_OK, player.Read());
      ASSERT_TRUE(player.pMsg->IsType(CDVDMsg::GENERAL_SYNCHRONIZE));
      ASSERT_TRUE(std::static_pointer_cast<CDVDMsgGeneralSynchronize>(player.pMsg)->Wait(
          0ms, SYNCSOURCE_AUDIO));
      EXPECT_FALSE(queue.ReceivedAbortRequest());
    }
    else
    {
      ASSERT_EQ(MSGQ_ABORT, player.Read());
      EXPECT_TRUE(queue.ReceivedAbortRequest());
      EXPECT_FALSE(player.pMsg);
    }
    EXPECT_EQ(std::future_status::ready, closing.done.get_future().wait_for(2s));
  }
}
} // namespace
