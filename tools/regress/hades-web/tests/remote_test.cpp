/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Kodi's servers of JSON-RPC, as they are (the port for programs and WebSockets, and the web server), with something in
 * the place of what carries the calls out: it says which one was carried out, and with which rights (remote_test.py).
 *
 * usage: remote_test <port> <port of the web, with the password kodi:secret> <port of the web, with none>
 * It takes lines: "allow <origin> ..." (advancedsettings.xml), "announce", "quit". */
#include "remote_stand_ins.h"

#include "network/TCPServer.h"
#include "network/WebServer.h"
#include "network/httprequesthandler/HTTPJsonRpcHandler.h"
#include "utils/JSONVariantParser.h"
#include "utils/JSONVariantWriter.h"
#include "utils/Variant.h"

#include <iostream>
#include <sstream>

std::vector<SOCKET> CreateTCPServerSocket(int port, bool local, int backlog, const char*)
{
  const int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0), on = 1;
  sockaddr_in at{};
  at.sin_family = AF_INET;
  at.sin_port = htons(port);
  at.sin_addr.s_addr = htonl(local ? INADDR_LOOPBACK : INADDR_ANY);
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
  if (bind(fd, reinterpret_cast<sockaddr*>(&at), sizeof at) || listen(fd, backlog))
    return {};
  return {fd};
}

//! One line at a time, from whichever thread
static std::mutex g_said;

namespace JSONRPC
{
namespace
{
CVariant Call(const CVariant& call, ITransportLayer* transport, IClient* client)
{
  const std::string method = StringUtils::ToLower(call["method"].asString());
  // (as methods.json says; of the others, what they ask for matters only in that it is more than to read)
  const bool reads = method == "jsonrpc.ping" || method == "jsonrpc.notifyall" || method == "files.getdirectory" ||
                     method == "videolibrary.getmovies";
  CVariant answer;
  answer["id"] = call["id"];
  if (reads || (client->GetPermissionFlags() & ~ReadData))
  {
    std::lock_guard lock(g_said);
    std::cout << "carried out: " << (transport->GetCapabilities() & Announcing ? "tcp " : "web ") << method;
    // (what was to be typed: whether it is the same that was sent)
    if (const std::string text = call["params"]["text"].asString(); !text.empty())
    {
      uint32_t sum = 2166136261u;
      for (const unsigned char c : text)
        sum = (sum ^ c) * 16777619u;
      std::cout << " " << text.size() << ":" << sum;
    }
    std::cout << std::endl;
    answer["result"] = method;
  }
  else
    answer["error"] = "Bad client permission.";
  return answer;
}
} // namespace

std::string CJSONRPC::MethodCall(const std::string& in, ITransportLayer* transport, IClient* client)
{
  CVariant asked, answer;
  if (!CJSONVariantParser::Parse(in, asked))
    answer["error"] = "Parse error.";
  else if (asked.isArray())
    for (auto one = asked.begin_array(); one != asked.end_array(); ++one)
      answer.push_back(Call(*one, transport, client));
  else
    answer = Call(asked, transport, client);
  std::string text;
  CJSONVariantWriter::Write(answer, text, true);
  return text;
}

void CJSONServiceDescription::Print(CVariant& result, ITransportLayer*, IClient*)
{
  result["description"] = "Kodi";
}
} // namespace JSONRPC

int main(int, char** v)
{
  CHTTPJsonRpcHandler handler;
  CWebServer locked, open;
  locked.RegisterRequestHandler(&handler);
  open.RegisterRequestHandler(&handler);
  if (!JSONRPC::CTCPServer::StartServer(atoi(v[1]), true) || !locked.Start(atoi(v[2]), "kodi", "secret") ||
      !open.Start(atoi(v[3]), "", ""))
    return 1;
  std::cout << "ready" << std::endl;
  for (std::string line; std::getline(std::cin, line) && line != "quit";)
  {
    std::istringstream words(line);
    std::string word;
    words >> word;
    if (word == "allow")
    {
      auto& allowed = CServiceBroker::GetSettingsComponent()->GetAdvancedSettings()->m_jsonAllowOrigins;
      allowed.clear();
      while (words >> word)
        allowed.push_back(word);
    }
    std::lock_guard lock(g_said);
    std::cout << "ready" << std::endl;
  }
  locked.Stop();
  open.Stop();
  JSONRPC::CTCPServer::StopServer(true);
  return 0;
}
