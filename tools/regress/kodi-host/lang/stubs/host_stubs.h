/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  The parts of Kodi that the language host test does not build (files, paths, the log, the
 *  service broker and the GUI), each the least that lets Kodi's own LocalizeStrings.cpp,
 *  POUtils.cpp and GUIUtils.cpp run on the files of the test. Every header of this folder
 *  includes this one; the test defines what is declared extern here.
 */
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <vector>

#include <strings.h>
#include <sys/types.h>

//! special://xbmc/ of the test (a folder of its own)
extern std::string g_hostXbmc;
//! what the code logged at LOGINFO, formatted
extern std::vector<std::string> g_hostInfo;
