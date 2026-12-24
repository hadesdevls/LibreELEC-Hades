// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades

#pragma once
#include <optional>
class CDataCacheCore
{
public:
  std::optional<int> GetAudioDialnormSent() { return m_sent; }
  void SetAudioDialnormSent(std::optional<int> sent) { m_sent = sent; }
private:
  std::optional<int> m_sent;
};
