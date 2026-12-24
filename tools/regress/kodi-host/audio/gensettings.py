# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
import re, sys
src = open(sys.argv[1]).read()
out = ["#pragma once", "#include <functional>", "#include <map>", "#include <mutex>", "#include <string>", "#include <memory>", "class CSettings", "{", "public:"]
for m in re.finditer(r'static constexpr auto (SETTING_AUDIOOUTPUT\w+|SETTING_VIDEO\w+|SETTING_MUSICPLAYER\w+)\s*=\s*\n?\s*("[^"]*")\s*;', src):
    out.append("  static constexpr auto %s = %s;" % m.groups())
out += ["""  // Inject one notification after a specific value has been read. Call back
  // outside the lock so the next setting can be changed from the callback.
  void AfterRead(const std::string& id, std::function<void()> fn)
  {
    std::lock_guard<std::mutex> l(lock);
    watch = id;
    afterRead.swap(fn);
  }
  int GetInt(const std::string& id) const
  {
    std::function<void()> notify;
    int value;
    {
      std::lock_guard<std::mutex> l(lock);
      auto i = ints.find(id);
      value = i == ints.end() ? 0 : i->second;
      if (afterRead && id == watch)
        notify.swap(afterRead);
    }
    if (notify)
      notify();
    return value;
  }
  std::string watch;
  mutable std::function<void()> afterRead;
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
