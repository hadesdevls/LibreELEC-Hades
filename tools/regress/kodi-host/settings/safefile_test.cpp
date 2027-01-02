// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
//
// safefile_test.cpp: a file of the settings is whole at any moment (SafeFile.cpp of the tree): stopped before each of its
// steps, with each of them failing, on a disk with no room, by a link, in a folder that is not to be written, and with its
// owner, its permissions and its attributes as they were. "t <folder>" on the disk of the test; "t <folder> full" runs as
// the root of a space of its own (unshare), whose disk is small.

#include "platform/posix/filesystem/SafeFile.h"
#include "steps.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>

#include <sys/mount.h>
#include <sys/xattr.h>

using namespace KODI::PLATFORM::POSIX::SAFEFILE;
namespace fs = std::filesystem;

namespace
{
int checks = 0, failed = 0;

void Check(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
  {
    ++failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

std::string Text(const std::string& path)
{
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

bool Put(const std::string& path, const std::string& text)
{
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  file << text;
  file.close();
  return !file.fail();
}

struct stat Stat(const std::string& path)
{
  struct stat st = {};
  lstat(path.c_str(), &st);
  return st;
}

bool IsWhole(const std::string& text)
{
  return text.starts_with("<a>") && text.ends_with("</a>");
}

std::string Body(char c, size_t size)
{
  return "<a>" + std::string(size - 7, c) + "</a>";
}

std::string Names(const std::string& folder)
{
  std::vector<std::string> names;
  for (const auto& one : fs::directory_iterator(folder))
    names.push_back(one.path().filename());
  std::ranges::sort(names);
  std::string all;
  for (const auto& name : names)
    all += (all.empty() ? "" : " ") + name;
  return all;
}

const std::string OLDEST = Body('1', 9000), OLD = Body('2', 9500), NEW = Body('3', 9800), CUT = OLD.substr(0, 4096);

struct Place
{
  explicit Place(std::string path) : folder(std::move(path)), file(folder + "/settings.xml")
  {
    chmod(folder.c_str(), 0755);
    fs::remove_all(folder);
    fs::create_directories(folder);
  }
  ~Place()
  {
    chmod(folder.c_str(), 0755);
    fs::remove_all(folder);
  }
  std::string folder, file;
};

void Plain(const std::string& root)
{
  Place at(root + "/plain");
  umask(022);
  Check(Save(at.file, OLDEST) && Text(at.file) == OLDEST && Names(at.folder) == "settings.xml", "a new file");
  Check((Stat(at.file).st_mode & 07777) == 0644, "a new file with the permissions of any other");

  chmod(at.file.c_str(), 0600);
  Check(Save(at.file, OLD) && Text(at.file) == OLD && Names(at.folder) == "settings.xml", "another in its place");
  Check((Stat(at.file).st_mode & 07777) == 0600, "its permissions stay");

  const auto before = Stat(at.file);
  steps::Watch([&] { Check(Save(at.file, OLD, Copy::BEFORE, IsWhole), "the same text"); });
  Check(steps::g_done.empty() && Stat(at.file).st_ino == before.st_ino, "what is there already is not written again");

  // it reaches the disk before it takes the name, and the name after
  steps::Watch([&] { Save(at.file, NEW, Copy::BEFORE, IsWhole); });
  const auto place = [&](const std::string& what)
  {
    for (size_t i = 0; i < steps::g_done.size(); ++i)
      if (steps::g_done[i].starts_with(what))
        return static_cast<int>(i);
    return -1;
  };
  const int named = place("rename " + at.file + ".new " + at.file), written = place("pwrite"), waited = place("fsync");
  Check(written >= 0 && waited > written && named > waited && steps::g_done.back().starts_with("fsync"),
        "on the disk before it has the name, and the name too before it is said to be saved");
  Check(steps::g_written == static_cast<int>(NEW.size()), "the copy is not written again");
  Check(Text(at.file + ".good") == OLD && Names(at.folder) == "settings.xml settings.xml.good", "the one before stays");
  Check((Stat(at.file + ".good").st_mode & 07777) == 0600, "the copy is as closed as the file");

  Check(!Save(at.folder + "/none/settings.xml", NEW) && errno == ENOENT, "a folder that is not there");
  Check(!fs::exists(at.folder + "/none"), "no folder is made");

  std::string text;
  Check(Read(at.folder + "/other", text) == State::MISSING && Read(at.folder, text) == State::FAILED &&
            Read(at.file, text) == State::READ && text == NEW,
        "what reading says");
}

void Copies(const std::string& root)
{
  Place at(root + "/copies");
  const std::string good = at.file + ".good";
  Put(at.file, OLDEST);
  Check(Save(at.file, OLD, Copy::BEFORE, IsWhole) && Text(good) == OLDEST, "the copy is the one before");
  Check(Save(at.file, NEW, Copy::BEFORE, IsWhole) && Text(good) == OLD, "and it follows");

  // one that is damaged never takes the place of the good one, nor is it lost
  Put(at.file, CUT);
  Check(Save(at.file, OLDEST, Copy::BEFORE, IsWhole) && Text(at.file) == OLDEST && Text(good) == OLD &&
            Text(at.file + ".damaged") == CUT,
        "a damaged one is not the copy, and is kept");
  Check(Names(at.folder) == "settings.xml settings.xml.damaged settings.xml.good", "nothing else is left");

  Place other(root + "/same");
  Check(Save(other.file, OLD, Copy::SAME) && Save(other.file, NEW, Copy::SAME) && Text(other.file + ".good") == NEW,
        "the same one twice");
  Check(Stat(other.file).st_ino != Stat(other.file + ".good").st_ino, "on other blocks of the disk");
}

void Aside(const std::string& root)
{
  Place at(root + "/aside");
  Check(SetAside(at.file).empty(), "nothing to keep");
  const std::string kept[] = {at.file + ".damaged", at.file + ".damaged-2", at.file + ".damaged-3"};
  for (int i = 0; i < 5; ++i)
  {
    const std::string bad = CUT + std::to_string(i);
    unlink(at.file.c_str());
    Put(at.file, bad);
    Check(SetAside(at.file) == kept[std::min(i, 2)] && Text(kept[std::min(i, 2)]) == bad, "kept " + std::to_string(i));
    Check(Text(at.file) == bad, "it stays until there is another " + std::to_string(i));
    Check(SetAside(at.file) == kept[std::min(i, 2)], "once each " + std::to_string(i));
  }
  Check(Text(kept[0]) == CUT + "0" && Text(kept[1]) == CUT + "1", "the first ones are not lost to the later");
  // the new one is another file: the one that is kept does not change with it
  Check(Save(at.file, NEW) && Text(at.file) == NEW && Text(kept[2]) == CUT + "4", "what is saved after does not reach it");
  Check(Names(at.folder) == "settings.xml settings.xml.damaged settings.xml.damaged-2 settings.xml.damaged-3",
        "nothing else is left");
}

void Links(const std::string& root)
{
  Place at(root + "/links");
  fs::create_directories(at.folder + "/elsewhere");
  const std::string real = at.folder + "/elsewhere/real.xml";
  Put(real, OLDEST);
  symlink("elsewhere/real.xml", at.file.c_str());
  Check(Save(at.file, OLD, Copy::BEFORE, IsWhole) && fs::is_symlink(at.file) && Text(real) == OLD, "a link stays a link");
  Check(Text(real + ".good") == OLDEST && CopyOf(at.file) == real + ".good", "the copy is where the file is");

  unlink(real.c_str());
  Check(Save(at.file, NEW) && fs::is_symlink(at.file) && Text(real) == NEW, "a link to what is not there makes it");

  const std::string twice = at.folder + "/twice.xml", name = at.folder + "/name.xml";
  Put(twice, OLD);
  link(twice.c_str(), name.c_str());
  Check(Save(twice, NEW, Copy::BEFORE, IsWhole) && Text(name) == NEW && Stat(name).st_ino == Stat(twice).st_ino,
        "a file with another name elsewhere is still the same file");

  const std::string more = at.folder + "/more.xml";
  Put(more, OLD);
  if (setxattr(more.c_str(), "user.hades", "here", 4, 0) == 0)
  {
    char value[8] = {};
    Check(Save(more, NEW) && Text(more) == NEW && getxattr(more.c_str(), "user.hades", value, sizeof(value)) == 4,
          "its attributes stay");
  }
}

void Closed(const std::string& root)
{
  Place at(root + "/closed");
  Put(at.file, OLD);
  chmod(at.folder.c_str(), 0555);
  Check(Save(at.file, NEW, Copy::BEFORE, IsWhole) && Text(at.file) == NEW, "in a folder that is not to be written, as before");
  chmod(at.folder.c_str(), 0755);
  chmod(at.file.c_str(), 0444);
  Check(!Save(at.file, OLD) && errno == EACCES && Text(at.file) == NEW, "a file that is not to be written");
}

//! What there is after any stop: the old one or the new one, whole, and so is its copy
void StopAndFail(const std::string& root, Copy copy, bool damaged, const std::string& what)
{
  Place at(root + "/steps");
  const std::string good = at.file + ".good";
  const auto before = [&]
  {
    fs::remove_all(at.folder);
    fs::create_directories(at.folder);
    Put(good, OLDEST);
    Put(at.file, damaged ? CUT : OLD);
  };
  bool whole = true, kept = true;
  const int all = steps::StopAtEach(
      before, [&] { Save(at.file, NEW, copy, IsWhole); },
      [&](int)
      {
        const std::string now = Text(at.file), safe = Text(good);
        whole = whole && (now == NEW || now == (damaged ? CUT : OLD));
        kept = kept && (IsWhole(safe) || (copy == Copy::SAME && safe.empty()));
        if (damaged && copy == Copy::BEFORE && now == NEW)
          kept = kept && Text(at.file + ".damaged") == CUT && safe == OLDEST;
      });
  Check(all > 3, what + ": it has steps (" + std::to_string(all) + ")");
  Check(whole, what + ": stopped at any step, one of the two is there whole");
  Check(kept, what + ": and so is the copy");

  // (the new text, until it is on the disk)
  before();
  steps::Watch([&] { Save(at.file, NEW, copy, IsWhole); });
  const auto first = [](const char* name, auto from)
  { return std::find_if(from, steps::g_done.end(), [name](const std::string& one) { return one.starts_with(name); }); };
  const auto written = first("pwrite", steps::g_done.begin()), waited = first("fsync", written);
  const int from = static_cast<int>(written - steps::g_done.begin()), to = static_cast<int>(waited - steps::g_done.begin());

  for (const int error : {EIO, ENOSPC, EPERM})
  {
    bool right = true, clean = true, untouched = true, apart = true;
    for (int at_step = 0; at_step < all; ++at_step)
    {
      before();
      bool saved = false;
      steps::g_fail_at = at_step;
      steps::g_error = error;
      steps::Watch([&] { saved = Save(at.file, NEW, copy, IsWhole); });
      const std::string now = Text(at.file);
      right = right && (saved ? now == NEW : now == (damaged ? CUT : OLD) || now == NEW);
      clean = clean && Names(at.folder).find(".new") == std::string::npos;
      untouched = untouched && (at_step < from || at_step > to || (!saved && now != NEW));
      apart = apart && (now != NEW || !fs::exists(good) || Stat(good).st_ino != Stat(at.file).st_ino);
    }
    Check(apart, what + ": and what is written over is not the copy too (" + strerror(error) + ")");
    if (error == EIO)
      Check(untouched, what + ": a disk that fails to write it does not get the one there is to write on");
    Check(right, what + ": with any step failing, it is whole and what is said is true (" + strerror(error) + ")");
    Check(clean || error == EIO, what + ": and nothing is left behind (" + strerror(error) + ")");
  }
}

void Threads(const std::string& root)
{
  Place at(root + "/threads");
  Put(at.file, OLD);
  std::atomic<bool> stop = false, whole = true;
  std::thread reads(
      [&]
      {
        while (!stop)
          if (!IsWhole(Text(at.file)))
            whole = false;
      });
  const auto saves = [&](char c)
  {
    for (int i = 0; i < 60; ++i)
      if (!Save(at.file, Body(c, 5000 + i), Copy::BEFORE, IsWhole))
        whole = false;
  };
  std::thread one(saves, 'x'), two(saves, 'y');
  one.join();
  two.join();
  stop = true;
  reads.join();
  Check(whole && IsWhole(Text(at.file + ".good")) && Names(at.folder) == "settings.xml settings.xml.good",
        "two that save at once, and one that reads");
}

//! Leaves \a blocks of 4 KB free
void Fill(const std::string& folder, int blocks)
{
  const int fd = open((folder + "/filling").c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  const std::string block(4096, 'f');
  off_t size = 0;
  while (write(fd, block.data(), block.size()) == static_cast<ssize_t>(block.size()))
    size += block.size();
  (void)!ftruncate(fd, size - static_cast<off_t>(blocks) * 4096);
  close(fd);
}

void Full(const std::string& root)
{
  fs::create_directories(root + "/disk");
  if (mount("none", (root + "/disk").c_str(), "tmpfs", 0, "size=512k") != 0)
  {
    Check(false, std::string("a small disk: ") + strerror(errno));
    return;
  }
  const std::string folder = root + "/disk/s";
  const auto room = [&] { unlink((root + "/disk/filling").c_str()); };
  {
    Place at(folder);
    Fill(root + "/disk", 1);
    Check(!Save(at.file, NEW) && errno == ENOSPC && Names(at.folder).empty(), "no room for a new one: nothing is left of it");
  }
  room();
  {
    Place at(folder);
    Put(at.file, OLD);
    Fill(root + "/disk", 0);
    Check(!Save(at.file, Body('9', 30000)) && errno == ENOSPC && Text(at.file) == OLD, "no room for a longer one: as it was");
    Check(Save(at.file, NEW) && Text(at.file) == NEW, "one that fits where it is, is saved");
  }
  room();
  {
    Place at(folder);
    Put(at.file, OLDEST);
    Save(at.file, OLD, Copy::BEFORE, IsWhole);
    Fill(root + "/disk", 0);
    Check(Save(at.file, NEW, Copy::BEFORE, IsWhole) && Text(at.file) == NEW && Text(at.file + ".good") == OLD,
          "with no room at all: the new one where the last copy was, and the one before is the copy");
    Check(Names(at.folder) == "settings.xml settings.xml.good", "nothing else is left");
    Check(!Save(at.file, Body('9', 30000), Copy::BEFORE, IsWhole) && Text(at.file) == NEW && Text(at.file + ".good") == OLD,
          "and a longer one leaves the two as they were");
  }
  {
    Place at(folder);
    bool whole = true;
    steps::StopAtEach(
        [&]
        {
          room();
          fs::remove_all(at.folder);
          fs::create_directories(at.folder);
          Put(at.file, OLDEST);
          Save(at.file, OLD, Copy::BEFORE, IsWhole);
          Fill(root + "/disk", 0);
        },
        [&] { Save(at.file, NEW, Copy::BEFORE, IsWhole); },
        [&](int) { whole = whole && (Text(at.file) == OLD || Text(at.file) == NEW); });
    Check(whole, "with no room, stopped at any step, one of the two is there whole");
  }
  room();
  {
    // a file mounted by itself, as the one of a container: no other can take its place
    Place at(folder);
    Put(at.file, OLD);
    Put(at.folder + "/host.xml", OLDEST);
    if (mount((at.folder + "/host.xml").c_str(), at.file.c_str(), nullptr, MS_BIND, nullptr) == 0)
    {
      Check(Save(at.file, NEW, Copy::BEFORE, IsWhole) && Text(at.file) == NEW && Text(at.folder + "/host.xml") == NEW,
            "a file mounted by itself is written where it is");
      umount(at.file.c_str());
    }
    else
      Check(false, "a file mounted by itself");
  }
  umount((root + "/disk").c_str());
}
} // namespace

int main(int argc, char** argv)
{
  const std::string root = argc > 1 ? argv[1] : ".";
  if (argc > 2)
    Full(root);
  else
  {
    Plain(root);
    Copies(root);
    Aside(root);
    Links(root);
    Closed(root);
    StopAndFail(root, Copy::NONE, false, "alone");
    StopAndFail(root, Copy::BEFORE, false, "with a copy");
    StopAndFail(root, Copy::BEFORE, true, "over a damaged one");
    StopAndFail(root, Copy::SAME, false, "twice");
    Threads(root);
  }
  std::printf("SAFE FILE%s %s: %d checks, %d failed\n", argc > 2 ? " FULL" : "", failed ? "FAILED" : "PASSED", checks, failed);
  return failed ? 1 : 0;
}
