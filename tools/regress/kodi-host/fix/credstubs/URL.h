// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// CURL for the host test of the credentials of an address (credentials_test.cpp): what CredentialOrigin.h names of
// it. An address is read as scheme://[user[:password]@]host[:port][/path][|options] and written back the same way,
// or without its user and password (GetWithoutUserDetails(), as Kodi's); the protocol is translated as Kodi's (dav
// to http, davs to https)
#pragma once

#include <string>

class CURL
{
public:
  CURL() = default;
  explicit CURL(const std::string& url)
  {
    std::string rest = url;
    if (const auto bar = rest.find('|'); bar != std::string::npos)
    {
      m_options = rest.substr(bar + 1);
      rest = rest.substr(0, bar);
    }
    const auto scheme = rest.find("://");
    if (scheme == std::string::npos)
    {
      m_path = rest;
      return;
    }
    m_protocol = rest.substr(0, scheme);
    rest = rest.substr(scheme + 3);
    const auto slash = rest.find('/');
    std::string authority = rest.substr(0, slash);
    m_path = slash == std::string::npos ? std::string() : rest.substr(slash);
    if (const auto at = authority.rfind('@'); at != std::string::npos)
    {
      const std::string user = authority.substr(0, at);
      authority = authority.substr(at + 1);
      const auto colon = user.find(':');
      m_user = user.substr(0, colon);
      m_password = colon == std::string::npos ? std::string() : user.substr(colon + 1);
    }
    if (const auto colon = authority.rfind(':'); colon != std::string::npos)
    {
      m_port = std::stoi(authority.substr(colon + 1));
      authority = authority.substr(0, colon);
    }
    m_host = authority;
  }

  std::string Get() const
  {
    std::string url = m_protocol + "://";
    if (!m_user.empty() || !m_password.empty())
      url += m_user + (m_password.empty() ? "" : ":" + m_password) + "@";
    url += m_host + (m_port > 0 ? ":" + std::to_string(m_port) : "") + m_path;
    if (!m_options.empty())
      url += "|" + m_options;
    return url;
  }
  std::string GetTranslatedProtocol() const
  {
    return m_protocol == "dav" ? "http" : m_protocol == "davs" ? "https" : m_protocol;
  }
  const std::string& GetHostName() const { return m_host; }
  int GetPort() const { return m_port; }
  const std::string& GetUserName() const { return m_user; }
  const std::string& GetPassWord() const { return m_password; }
  const std::string& GetProtocolOptions() const { return m_options; }
  std::string GetWithoutUserDetails(bool /* redact */ = false) const
  {
    CURL url(*this);
    url.m_user.clear();
    url.m_password.clear();
    return url.Get();
  }
  void SetProtocol(const std::string& protocol) { m_protocol = protocol; }
  void SetProtocolOptions(const std::string& options) { m_options = options; }
  void SetUserName(const std::string& user) { m_user = user; }
  void SetPassword(const std::string& password) { m_password = password; }

private:
  std::string m_protocol;
  std::string m_user;
  std::string m_password;
  std::string m_host;
  int m_port = 0;
  std::string m_path;
  std::string m_options;
};
