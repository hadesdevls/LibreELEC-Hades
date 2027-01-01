// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// airplay_threads_test.cpp: the AirPlay server (AirPlayServer.cpp) stopped while an announcement is being handled and
// while a request is, with Kodi's announcements and threads, and a connection to its port
// (built with -fno-access-control: the server that runs is private)
#include "airplay_world.h"

#include "AirPlayServer.h"
#include "cases.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

using namespace ANNOUNCEMENT;

World world;

namespace
{
std::atomic<int> port{0};
std::atomic<bool> known{true}; // whether the server that a request is for was there to the end of every one
} // unnamed namespace

std::vector<SOCKET> CreateTCPServerSocket(int, bool, int backlog, const char*)
{
  const int s = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in at{};
  at.sin_family = AF_INET;
  at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t size = sizeof(at);
  if (bind(s, reinterpret_cast<sockaddr*>(&at), size) != 0 || listen(s, backlog) != 0)
    return {};
  getsockname(s, reinterpret_cast<sockaddr*>(&at), &size);
  port = ntohs(at.sin_port);
  return {s};
}

// A request that plays or sets the volume, which keeps the one of before (ProcessRequest())
void CAirPlayServer::CTCPClient::PushBuffer(CAirPlayServer*, const char*, int, std::string&, std::map<std::string, int>&)
{
  ++world.requests;
  if (world.onRequest)
    world.onRequest();
  CAirPlayServer::backupVolume();
  known = known && ServerInstance != nullptr;
}
void CAirPlayServer::CTCPClient::Copy(const CTCPClient& client)
{
  m_socket = client.m_socket;
  m_cliaddr = client.m_cliaddr;
  m_addrlen = client.m_addrlen;
  m_sessionCounter = client.m_sessionCounter;
}
void CAirPlayServer::CTCPClient::Disconnect()
{
  if (m_socket != INVALID_SOCKET)
    close(m_socket);
  m_socket = INVALID_SOCKET;
}
void CAirPlayServer::CTCPClient::ComposeReverseEvent(std::string&, std::string&, int) {}

namespace
{
struct Kodi
{
  std::shared_ptr<CAnnouncementManager> announcements{std::make_shared<CAnnouncementManager>()};
  Kodi()
  {
    CServiceBroker::Announcements() = announcements;
    announcements->Start();
    Check(CAirPlayServer::StartServer(7000, true) && Until([] { return CAirPlayServer::IsRunning(); }), "the server runs");
  }
  size_t Listeners()
  {
    std::unique_lock l(announcements->m_announcersCritSection);
    return announcements->m_announcers.size();
  }
};

struct Client
{
  int s{socket(AF_INET, SOCK_STREAM, 0)};
  Client()
  {
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    at.sin_port = htons(static_cast<uint16_t>(port));
    Check(connect(s, reinterpret_cast<sockaddr*>(&at), sizeof(at)) == 0 && send(s, "x", 1, 0) == 1, "a request is sent");
  }
  ~Client() { close(s); }
};
} // unnamed namespace

int main()
{
  Case("stopped while it handles an announcement",
       []
       {
         Kodi kodi;
         Gate gate;
         world.onPhotos = [&gate] { gate.Pass(); };
         {
           Doing stopping([] { CAirPlayServer::StopServer(true); });
           Check(gate.Came(), "the stop began");
           kodi.announcements->Announce(Player, "OnPlay");
           std::this_thread::sleep_for(100ms);
           gate.Open();
           Check(stopping.Ended(), "both end");
         }
         Check(kodi.Listeners() == 0 && !CAirPlayServer::IsRunning(), "nothing of it is left");
       });
  Case("stopped while it handles a request",
       []
       {
         Kodi kodi;
         Gate gate;
         world.onRequest = [&gate] { gate.Pass(); };
         Client client;
         Check(gate.Came(), "it is being handled");
         {
           Doing stopping([] { CAirPlayServer::StopServer(true); });
           std::this_thread::sleep_for(100ms);
           gate.Open();
           Check(stopping.Ended(), "both end");
         }
         Check(world.volumes == 1 && known, "the request was handled to its end by the server that got it");
         Check(kodi.Listeners() == 0 && !CAirPlayServer::IsRunning(), "nothing of it is left");
       });
  Case("stopped as it starts",
       []
       {
         Gate gate;
         world.onStart = [&gate] { gate.Pass(); };
         Kodi kodi;
         Check(gate.Came(), "its thread begins");
         {
           Doing stopping([] { CAirPlayServer::StopServer(true); });
           Check(Until([] { return CAirPlayServer::ServerInstance->m_bStop.load(); }), "it is told to stop");
           gate.Open();
           Check(stopping.Ended(), "and does");
         }
         Check(kodi.Listeners() == 0, "nothing of it is left");
       });
  Case("stopped and started by several at once",
       []
       {
         Kodi kodi;
         const auto start = [] { for (int i = 0; i < 3; ++i) CAirPlayServer::StartServer(7000, true); };
         const auto stop = [] { for (int i = 0; i < 3; ++i) CAirPlayServer::StopServer(true); };
         {
           Doing one(start), other(stop), another(start);
           // (each stop takes up to the second that the thread waits for a connection)
           Check(one.Ended(30s) && other.Ended(30s) && another.Ended(30s), "all end");
         }
         Check(CAirPlayServer::StartServer(7000, true) && kodi.Listeners() == 1, "one server is left");
         {
           Client client;
           Check(Until([] { return world.volumes == 1; }), "and it answers");
         }
         CAirPlayServer::StopServer(false);
         Check(Until([] { return !CAirPlayServer::IsRunning(); }), "it stops without a wait");
         CAirPlayServer::StopServer(true);
         CAirPlayServer::StopServer(true);
         Check(kodi.Listeners() == 0, "and is gone");
       });
  return Result("AIRPLAY THREADS");
}
