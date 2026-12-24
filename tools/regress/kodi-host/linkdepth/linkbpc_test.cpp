/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Host test of the depth that amdgpu, i915 and xe say they send (windowing/gbm/LinkBpc.h), on a debugfs made in the
 * folder of the first argument:
 *  1. the file of each driver, and none for nvidia-drm and the drivers without one;
 *  2. what the file says, as the kernel writes it, and everything else as "not known";
 *  3. the reader: it never reads on the thread that asks, never gives an output the depth of another one, throws away
 *     a reading that a change of the output overtook, reads once for each output, and again only while the page is
 *     open; a task that ends after the reader is gone writes nothing freed (AddressSanitizer).
 * Built with -I <Kodi tree>/xbmc; each failure prints FAIL; the last line says PASSED or FAILED.
 */
#include "windowing/gbm/LinkBpc.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace KODI::WINDOWING::GBM;

namespace
{
int g_checks = 0;
int g_failures = 0;
void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}
void Write(const std::string& file, const std::string& text)
{
  std::filesystem::create_directories(std::filesystem::path(file).parent_path());
  std::ofstream(file, std::ios::trunc) << text;
}
} // namespace

int main(int argc, char** argv)
{
  const std::string root = std::string(argc > 1 ? argv[1] : ".") + "/debug";
  // 1. the files, as the kernel names them (drm_debugfs_crtc_add(), amdgpu_dm_debugfs.c, intel_display_debugfs.c)
  Check(LINK_BPC::FileOf("amdgpu", 1, 0) == "/sys/kernel/debug/dri/1/crtc-0/amdgpu_current_bpc", "the file of amdgpu");
  Check(LINK_BPC::FileOf("i915", 0, 2) == "/sys/kernel/debug/dri/0/crtc-2/i915_current_bpc", "the file of i915");
  Check(LINK_BPC::FileOf("xe", 0, 1) == "/sys/kernel/debug/dri/0/crtc-1/i915_current_bpc", "the file of xe");
  for (const char* driver : {"nvidia-drm", "nouveau", "virtio_gpu", ""})
    Check(LINK_BPC::FileOf(driver, 0, 0).empty(), std::string("no file of ") + driver);

  // 2. what they say
  Check(LINK_BPC::Parse("Current: 8\n") == 8, "8 bits");
  Check(LINK_BPC::Parse("Current: 10\n") == 10, "10 bits");
  Check(LINK_BPC::Parse("Current: 12\n") == 12, "12 bits");
  Check(LINK_BPC::Parse("Current: 6") == 6, "6 bits, without the end of the line");
  Check(LINK_BPC::Parse("Current: 16\n") == 16, "16 bits");
  Check(LINK_BPC::Parse("Current: 8\nMaximum: 12\n") == 8, "the first line, where there are more");
  for (const char* text : {"", "Current: ", "Current: \n", "Current: 0\n", "Current: 9\n", "Current: 24\n", "Current: 8 bpc\n",
                           "Current: -8\n", "Maximum: 12\n", "8\n", "current: 8\n", "Current: 99999999999\n"})
    Check(LINK_BPC::Parse(text) == 0, std::string("not a depth: ") + text);

  // 3. the reader
  const std::string file = LINK_BPC::FileOf("i915", 0, 0, root);
  Check(LINK_BPC::Read(file) == 0, "a file that is not there");
  Write(file, "Current: 8\n");
  Check(LINK_BPC::Read(file) == 8, "the file read");
  std::vector<std::function<void()>> tasks;
  auto reader = std::make_unique<LINK_BPC::CReader>([&tasks](std::function<void()> task) { tasks.push_back(std::move(task)); });
  const auto run = [&tasks]
  {
    std::vector<std::function<void()>> now;
    now.swap(tasks);
    for (const auto& task : now)
      task();
  };
  Check(reader->Of("menus", file, false) == 0 && tasks.size() == 1, "nothing is known at first, and it is asked elsewhere");
  Check(reader->Of("menus", file, true) == 0 && tasks.size() == 1, "one task at a time");
  run();
  Check(reader->Of("menus", file, false) == 8 && tasks.empty(), "known, and not read again with the page closed");
  Write(file, "Current: 12\n");
  Check(reader->Of("menus", file, true) == 8 && tasks.size() == 1, "read again with the page open, the last one meanwhile");
  run();
  Check(reader->Of("menus", file, false) == 12, "... and the new one is given");
  Check(reader->Of("film", file, false) == 0 && tasks.size() == 1, "another output: the depth of the one before is not its own");
  // the output changes again before the task runs: what it reads may be of either
  Check(reader->Of("menus", file, false) == 0 && tasks.size() == 1, "back to the first one while the task waits");
  run();
  Check(reader->Of("menus", file, false) == 0 && tasks.size() == 1, "a reading that a change overtook is thrown away");
  run();
  Check(reader->Of("menus", file, false) == 12, "... and the one after it is taken");
  // a file that cannot be read (a kernel that is locked down): asked once, not known
  std::filesystem::remove(file);
  Check(reader->Of("locked", file, false) == 0 && tasks.size() == 1, "a file that went");
  run();
  Check(reader->Of("locked", file, false) == 0 && tasks.empty(), "not known, and not asked for ever");
  Check(reader->Of("none", "", true) == 0 && tasks.empty(), "a driver without the file: nothing is read");
  // the reader goes while its task waits
  Write(file, "Current: 10\n");
  Check(reader->Of("end", file, false) == 0 && tasks.size() == 1, "the last question");
  reader.reset();
  run();

  std::printf("LINKBPC-TEST %s: %d checks, %d failed\n", g_failures ? "FAILED" : "PASSED", g_checks, g_failures);
  return g_failures ? 1 : 0;
}
