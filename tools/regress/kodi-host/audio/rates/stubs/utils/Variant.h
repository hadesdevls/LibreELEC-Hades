// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
#pragma once
#include <string>
struct CVariant
{
  CVariant() = default;
  explicit CVariant(std::string value) : text(std::move(value)) {}
  std::string text;
};
