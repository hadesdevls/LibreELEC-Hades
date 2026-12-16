# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
import re, sys
src = open(sys.argv[1]).read()
out = ["#pragma once", "#include <map>", "#include <mutex>", "#include <string>", "#include <memory>", "class CSettings", "{", "public:"]
for m in re.finditer(r'static constexpr auto (SETTING_AUDIOOUTPUT\w+|SETTING_VIDEO\w+|SETTING_MUSICPLAYER\w+)\s*=\s*\n?\s*("[^"]*")\s*;', src):
    out.append("  static constexpr auto %s = %s;" % m.groups())
out += ["""  int GetInt(const std::string& id) const { std::lock_guard<std::mutex> l(lock); auto i = ints.find(id); return i == ints.end() ? 0 : i->second; }
  bool GetBool(const std::string& id) const { return GetInt(id) != 0; }
  double GetNumber(const std::string& id) const { return GetInt(id); }
  std::string GetString(const std::string& id) const { std::lock_guard<std::mutex> l(lock); auto i = strings.find(id); return i == strings.end() ? std::string() : i->second; }
  bool SetString(const std::string& id, const std::string& v) { std::lock_guard<std::mutex> l(lock); strings[id] = v; return true; }
  bool SetInt(const std::string& id, int v) { std::lock_guard<std::mutex> l(lock); ints[id] = v; return true; }
  bool SetBool(const std::string& id, bool v) { return SetInt(id, v); }
  bool Save() { return true; }
  mutable std::mutex lock;
  std::map<std::string, int> ints;
  std::map<std::string, std::string> strings;
};"""]
open(sys.argv[2], "w").write("\n".join(out) + "\n")
