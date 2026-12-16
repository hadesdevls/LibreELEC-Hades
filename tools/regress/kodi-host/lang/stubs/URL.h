/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include "host_stubs.h"

class CURL
{
public:
  explicit CURL(const std::string& url) : m_url(url) {}
  const std::string& Get() const { return m_url; }

private:
  std::string m_url;
};
