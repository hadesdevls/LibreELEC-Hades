// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// a stub of utils/log.h of Kodi for logind_test.cpp: a line per message, with its arguments in place of each {}
#pragma once
#include <cstdio>
#include <sstream>
#include <string>
enum { LOGDEBUG, LOGINFO, LOGWARNING, LOGERROR };
constexpr unsigned LOGDBUS = 1u << 12;
struct CLog
{
  template<typename... A>
  static void Log(int, const char* f, A&&... a)
  {
    std::ostringstream o;
    Put(o, f, a...);
    std::printf("log: %s\n", o.str().c_str());
  }
  template<typename... A>
  static void Log(int level, unsigned, const char* f, A&&... a)
  {
    Log(level, f, a...);
  }

private:
  static void Out(std::ostringstream& o, const char* s) { o << (s ? s : "(null)"); }
  static void Out(std::ostringstream& o, char* s) { o << (s ? s : "(null)"); }
  template<typename T>
  static void Out(std::ostringstream& o, const T& t)
  {
    o << t;
  }
  static void Put(std::ostringstream& o, const char* f)
  {
    for (; *f; ++f)
    {
      if ((f[0] == '{' && f[1] == '{') || (f[0] == '}' && f[1] == '}'))
        ++f;
      o << *f;
    }
  }
  template<typename T, typename... A>
  static void Put(std::ostringstream& o, const char* f, T&& t, A&&... a)
  {
    for (; *f; ++f)
    {
      if (f[0] == '{' && f[1] == '}')
      {
        Out(o, t);
        Put(o, f + 2, a...);
        return;
      }
      if ((f[0] == '{' && f[1] == '{') || (f[0] == '}' && f[1] == '}'))
        ++f;
      o << *f;
    }
  }
};
