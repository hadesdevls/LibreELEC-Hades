// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests of the loader of the GUI's large images: a file on a server is remote (as URIUtils::IsRemote())
#include <string>
class URIUtils
{
public:
  static bool IsRemote(const std::string& path) { return path.rfind("http://", 0) == 0; }
};
