// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Kodi's CDigest (utils/Digest.h) for the host tests of HttpSourceMemory.cpp (its fingerprints of credentials): the
// host has no headers of OpenSSL, and what the tests ask of a digest is that the same text gives the same one and
// another text another. This one writes 64 hexadecimal digits of four std::hash values of the text: not a
// cryptographic digest, which Kodi's is (SHA-256 of OpenSSL).
#pragma once

#include <cstdio>
#include <functional>
#include <string>

namespace KODI::UTILITY
{
class CDigest
{
public:
  enum class Type
  {
    MD5,
    SHA1,
    SHA256,
    SHA512,
    INVALID,
  };

  static std::string Calculate(Type type, std::string const& data)
  {
    std::string out;
    for (char salt = 'a'; salt <= 'd'; salt++)
    {
      char hex[17];
      std::snprintf(hex, sizeof hex, "%016zx",
                    std::hash<std::string>{}(std::string(1, salt) + std::to_string(static_cast<int>(type)) + data));
      out += hex;
    }
    return out;
  }
};
} // namespace KODI::UTILITY
