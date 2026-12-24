/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  profilesio_test.cpp: the picture profiles in a file (xbmc/settings/HadesProfilesFile.h), run in a folder of its
 *  own: an exported file read back byte for byte as the profiles it was made from, named for the day and never in
 *  the place of a file that is there (nor through a link); a file to import read only where it is a regular file
 *  reached without a link, at most MAX_TEXT bytes and a newline (CR LF too), whole or not at all, each value one that
 *  its setting offers; the question answered "no" or closed without an answer: nothing replaced, nothing written; the
 *  profiles there were kept before they are replaced (one copy), kept as they were where the new ones are not saved,
 *  and brought back by Undo, which lets the copy go. Built against the Kodi tree under test (-I <tree>/xbmc). Prints
 *  FAIL lines and "ALL PASSED: n of n" last.
 */

#include "settings/HadesProfilesFile.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

namespace P = KODI::SETTINGS::PROFILES;
namespace F = KODI::SETTINGS::PROFILES::FILES;

static int g_checks = 0;
static int g_failed = 0;

static void Need(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

// the values the settings of a profile offer, as Kodi's ValidFor() reads them from settings.xml
static bool Valid(const std::string& id, int value)
{
  if (!P::IsProfileSetting(id))
    return false;
  if (id == "videoscreen.hadesdvnotrims" || id == "videoscreen.hadesdvtrimpass" ||
      id == "videoscreen.hadesdvtrimpasshdr" || id == "videoscreen.hadeshdr10specks")
    return value == 0 || value == 1;
  if (id == "videoscreen.hadesdvexpand" || id == "videoscreen.hadesdvbrighter")
    return value >= 0 && value <= 2;
  if (id == "videoscreen.hadesdvblacklift")
    return value >= 0 && value <= 256;
  // (2.0, on the steps of their settings)
  if (id == "videoscreen.hadesdvbrighterstart")
    return value >= 100 && value <= 1000 && value % 50 == 0;
  if (id == "videoscreen.hadesdvbrighteramount")
    return value >= 0 && value <= 100 && value % 5 == 0;
  return value >= 0 && value <= 4;
}

static std::string g_dir;

static std::string In(const std::string& name)
{
  return g_dir + "/" + name;
}

static std::string Bytes(const std::string& path)
{
  std::ifstream in(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

static void Put(const std::string& path, const std::string& bytes)
{
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out << bytes;
}

static bool There(const std::string& path)
{
  struct stat st{};
  return lstat(path.c_str(), &st) == 0;
}

// the files of the folder, by name
static std::vector<std::string> Files()
{
  std::vector<std::string> names;
  for (const auto& e : std::filesystem::directory_iterator(g_dir))
    names.push_back(e.path().filename().string());
  return names;
}

static std::vector<P::Profile> Mine()
{
  P::Profile night;
  night.name = "Película, noche";
  night.format = P::Format::DV7;
  night.peak.any = false;
  night.peak.above = 0;
  night.peak.upTo = 1000;
  night.sets = {{"videoscreen.hadesdvexpand", 1}, {"videoscreen.hadesdvblacklift", 64}};
  P::Profile tv;
  tv.name = "HDR10 on the TV";
  tv.format = P::Format::HDR10;
  tv.display.any = false;
  tv.display.maker = 0x1E6D;
  tv.display.product = 0xC0A5;
  tv.display.model = "LG TV SSCR2";
  tv.sets = {{"videoscreen.hadeshdr10brightness", 2}, {"videoscreen.hadeshdr10specks", 1}};
  return {night, tv};
}

static std::vector<P::Profile> Theirs()
{
  P::Profile p;
  p.name = "Bright room";
  p.format = P::Format::ANY_HDR;
  p.sets = {{"videoscreen.hadesdvcm40", 2}};
  return {p};
}

// a question that records whether it was asked and with what, and answers as told
struct Asker
{
  explicit Asker(F::Answer a) : answer(a) {}
  F::Answer answer;
  int asked = 0;
  std::vector<P::Profile> shown;
  F::Answer operator()(const std::vector<P::Profile>& profiles)
  {
    ++asked;
    shown = profiles;
    return answer;
  }
};

// the settings as Kodi keeps them: the profiles saved, or not (a save that fails)
struct Store
{
  bool works = true;
  int saves = 0;
  std::vector<P::Profile> kept;
  bool operator()(const std::vector<P::Profile>& profiles)
  {
    ++saves;
    if (works)
      kept = profiles;
    return works;
  }
};

static F::Result Import(const std::string& file, const std::string& current, Asker& ask, Store& store)
{
  return F::Import(file, In(F::BACKUP_NAME), current, Valid, std::ref(ask), std::ref(store));
}

static void Names()
{
  Need(F::DefaultName(2026, 12, 10) == "hades-picture-profiles-2026-12-10.txt", "the name of the day");
  Need(F::DefaultName(2027, 1, 5) == "hades-picture-profiles-2027-01-05.txt", "the name of the day: two digits");
  Need(F::DefaultName(2027, 1, 5, 3) == "hades-picture-profiles-2027-01-05-3.txt", "the third of a day: -3");
}

static void Exported()
{
  const std::vector<P::Profile> mine = Mine();
  const F::Result one = F::Export(g_dir, mine, 2026, 12, 10);
  Need(one.outcome == F::Outcome::DONE && one.path == In("hades-picture-profiles-2026-12-10.txt"),
       "exported into the folder, named for the day: " + one.path);
  const std::string bytes = Bytes(one.path);
  Need(bytes == P::Serialize(mine) + "\n", "the file is the text of the profiles and a newline");
  const F::Read back = F::ReadLocal(one.path);
  Need(back.refusal == F::Refusal::NONE && back.profiles == mine, "read back: the same profiles (" + back.why + ")");
  Need(back.refusal == F::Refusal::NONE && F::FileText(back.profiles) == bytes,
       "read back and written again: byte for byte");

  // a second one that day, of other profiles: beside the first, which stays as it was
  const F::Result two = F::Export(g_dir + "/", Theirs(), 2026, 12, 10);
  Need(two.outcome == F::Outcome::DONE && two.path == In("hades-picture-profiles-2026-12-10-2.txt"),
       "a second that day: -2, " + two.path);
  Need(Bytes(one.path) == bytes, "a second that day: the first is not written over");
  Need(Bytes(two.path) == F::FileText(Theirs()), "a second that day: its own profiles");

  // a link with the name of the day, to a file elsewhere: neither the link nor its file is written
  const std::string victim = In("victim.txt");
  Put(victim, "keep me\n");
  Need(symlink(victim.c_str(), In("hades-picture-profiles-2026-12-11.txt").c_str()) == 0, "a link made");
  Need(symlink(In("nowhere").c_str(), In("hades-picture-profiles-2026-12-11-2.txt").c_str()) == 0,
       "a link to nothing made");
  const F::Result three = F::Export(g_dir, mine, 2026, 12, 11);
  Need(three.outcome == F::Outcome::DONE && three.path == In("hades-picture-profiles-2026-12-11-3.txt"),
       "names taken by links: the next one, " + three.path);
  Need(Bytes(victim) == "keep me\n" && !There(In("nowhere")), "nothing written through a link");

  // where it cannot be made
  Need(F::Export(In("no-such-folder"), mine, 2026, 12, 12).outcome == F::Outcome::FAILED,
       "a folder that is not there: not done");
  Need(F::Export("relative/folder", mine, 2026, 12, 12).outcome == F::Outcome::FAILED,
       "a path that is not local: not done");
  Need(F::Export(g_dir, {}, 2026, 12, 12).outcome == F::Outcome::FAILED, "no profiles: nothing exported");
  Need(!There(In("hades-picture-profiles-2026-12-12.txt")), "nothing written where it was not done");

  unlink(one.path.c_str());
  unlink(two.path.c_str());
  unlink(three.path.c_str());
  unlink(In("hades-picture-profiles-2026-12-11.txt").c_str());
  unlink(In("hades-picture-profiles-2026-12-11-2.txt").c_str());
  unlink(victim.c_str());
}

static void ReadRules()
{
  const std::string text = P::Serialize(Mine());
  Put(In("lf.txt"), text + "\n");
  Put(In("crlf.txt"), text + "\r\n");
  Put(In("bare.txt"), text);
  Need(F::ReadLocal(In("lf.txt")).profiles == Mine(), "a newline at the end: read");
  Need(F::ReadLocal(In("crlf.txt")).profiles == Mine(), "CR LF at the end (a file from Windows): read");
  Need(F::ReadLocal(In("bare.txt")).profiles == Mine(), "no newline at the end: read");
  Put(In("two.txt"), text + "\n\n");
  Need(F::ReadLocal(In("two.txt")).refusal == F::Refusal::NOT_PROFILES, "two newlines: not read");

  Put(In("bad.txt"), "v1;Night,dv7,*,*,videoscreen.hadesdvexpand=1,\n");
  Need(F::ReadLocal(In("bad.txt")).refusal == F::Refusal::NOT_PROFILES, "a text not read whole: refused");
  Put(In("brackets.txt"), "v1;%5BCOLOR red%5DNight,dv7,*,*,videoscreen.hadesdvexpand=1\n");
  Need(F::ReadLocal(In("brackets.txt")).refusal == F::Refusal::NOT_PROFILES,
       "a file with a name with [ or ]: refused, as the saved text would be");
  Put(In("v2.txt"), "v2;Night,dv7,*,*,videoscreen.hadesdvexpand=1\n");
  Need(F::ReadLocal(In("v2.txt")).refusal == F::Refusal::NOT_PROFILES, "v2 without the video field: refused");
  Put(In("binary.txt"), std::string("\x7f" "ELF\x02\x01\x01\0\0\0", 10));
  Need(F::ReadLocal(In("binary.txt")).refusal == F::Refusal::NOT_PROFILES, "a program: refused");
  Put(In("empty.txt"), "");
  Need(F::ReadLocal(In("empty.txt")).refusal == F::Refusal::EMPTY, "an empty file: no profiles to import");
  Put(In("none.txt"), "v1\n");
  Need(F::ReadLocal(In("none.txt")).refusal == F::Refusal::EMPTY, "v1 alone: no profiles to import");
  Need(F::ReadLocal(In("none.txt"), true).refusal == F::Refusal::NONE, "v1 alone: read as a copy of none");
  // the settings that a profile sets since 2.0: the trims where Dolby Vision is mapped to an HDR display, the
  // curve of Dolby Vision as SDR and brighter than mastered, with where it starts and how much of its rise it gives
  Put(In("v20.txt"), "v1;Grade,dv,*,*,videoscreen.hadesdvtrimpasshdr=0+videoscreen.hadesdvbrighter=1+"
                     "videoscreen.hadesdvsdrcurve=2+videoscreen.hadesdvbrighterstart=400+"
                     "videoscreen.hadesdvbrighteramount=60\n");
  const F::Read v20 = F::ReadLocal(In("v20.txt"));
  Need(v20.refusal == F::Refusal::NONE && v20.profiles.size() == 1 && v20.profiles[0].sets.size() == 5,
       "a file with the trims for an HDR display, brighter with its start and its share, and the curve as "
       "SDR: read");

  // the size: the file is looked at before it is read, and never more than MAX_TEXT bytes and a newline held
  Put(In("large.txt"), std::string(P::MAX_TEXT + 3, 'x'));
  const F::Read large = F::ReadLocal(In("large.txt"));
  Need(large.refusal == F::Refusal::TOO_LARGE, "one byte more than MAX_TEXT and CR LF: too large");
  Need(large.bytes.empty(), "too large: none of it read");
  Put(In("huge.txt"), std::string(4 * 1024 * 1024, 'v'));
  const F::Read huge = F::ReadLocal(In("huge.txt"));
  Need(huge.refusal == F::Refusal::TOO_LARGE && huge.bytes.size() <= P::MAX_TEXT + 2,
       "4 MB: too large, and not held (" + std::to_string(huge.bytes.size()) + " bytes)");
  Need(F::FromBytes(std::string(P::MAX_TEXT + 3, 'x'), false).refusal == F::Refusal::TOO_LARGE,
       "the bytes alone: too large");
  const std::string longest = "v1;" + std::string(P::MAX_TEXT - 2, 'x');
  Need(F::FromBytes(longest + "\n", false).refusal == F::Refusal::TOO_LARGE,
       "a text longer than MAX_TEXT that fits with its newline: too large");

  // what is not a regular file reached without a link
  Need(symlink(In("lf.txt").c_str(), In("link.txt").c_str()) == 0, "a link made");
  const F::Read linked = F::ReadLocal(In("link.txt"));
  Need(linked.refusal == F::Refusal::LINK && linked.profiles.empty(), "a link to good profiles: refused");
  Need(mkfifo(In("fifo.txt").c_str(), 0600) == 0, "a pipe made");
  alarm(20); // (a pipe opened for reading waits for a writer: the test ends there)
  Need(F::ReadLocal(In("fifo.txt")).refusal == F::Refusal::NOT_REGULAR, "a pipe: refused, not waited on");
  alarm(0);
  Need(mkdir(In("folder.txt").c_str(), 0700) == 0, "a folder made");
  Need(F::ReadLocal(In("folder.txt")).refusal == F::Refusal::NOT_REGULAR, "a folder: refused");
  Need(F::ReadLocal("/dev/null").refusal == F::Refusal::NOT_REGULAR, "a device: refused");
  Need(F::ReadLocal("relative.txt").refusal == F::Refusal::NOT_REGULAR, "a path that is not local: refused");
  Need(F::ReadLocal("smb://server/share/profiles.txt").refusal == F::Refusal::NOT_REGULAR,
       "a share of the network: refused");
  Need(F::ReadLocal(In("not-there.txt")).refusal == F::Refusal::UNREADABLE, "a file that is not there: refused");
  Need(chmod(In("bare.txt").c_str(), 0) == 0, "a file made unreadable");
  if (geteuid() != 0)
    Need(F::ReadLocal(In("bare.txt")).refusal == F::Refusal::UNREADABLE, "a file that cannot be read: refused");

  for (const char* name : {"lf.txt", "crlf.txt", "bare.txt", "two.txt", "bad.txt", "v2.txt", "binary.txt",
                           "empty.txt", "none.txt", "v20.txt", "brackets.txt", "large.txt", "huge.txt", "link.txt",
                           "fifo.txt"})
    unlink(In(name).c_str());
  rmdir(In("folder.txt").c_str());
}

static void Imported()
{
  const std::string backup = In(F::BACKUP_NAME);
  const std::string current = P::Serialize(Mine());
  Put(In("theirs.txt"), F::FileText(Theirs()));

  // "no", and a question closed without an answer: nothing replaced, nothing written
  for (const F::Answer answer : {F::Answer::NO, F::Answer::CLOSED})
  {
    const std::string how = answer == F::Answer::NO ? "no" : "closed without an answer";
    Asker ask{answer};
    Store store;
    const F::Result r = Import(In("theirs.txt"), current, ask, store);
    Need(r.outcome == F::Outcome::DECLINED, how + ": declined");
    Need(ask.asked == 1 && ask.shown == Theirs(), how + ": asked once, with the profiles of the file");
    Need(store.saves == 0, how + ": nothing saved");
    Need(!There(backup) && !There(backup + ".import"), how + ": no copy written");
    unlink(backup.c_str()); // (each case on its own)
    unlink((backup + ".import").c_str());
  }

  // a file refused: not even asked
  Put(In("bad-value.txt"), "v1;Night,dv7,*,*,videoscreen.hadesdvexpand=9\n");
  Put(In("bad-setting.txt"), "v1;Night,dv7,*,*,videoplayer.hadesscopes=1\n");
  Put(In("bad-text.txt"), "v1;Night,dv7\n");
  Put(In("none.txt"), "v1\n");
  // (2.0) a start of brighter than mastered off the step of its setting
  Put(In("bad-step.txt"), "v1;Night,dv7,*,*,videoscreen.hadesdvbrighterstart=420\n");
  Need(symlink(In("theirs.txt").c_str(), In("theirs-link.txt").c_str()) == 0, "a link made");
  for (const char* name :
       {"bad-value.txt", "bad-setting.txt", "bad-text.txt", "theirs-link.txt", "none.txt", "bad-step.txt"})
  {
    Asker ask{F::Answer::YES};
    Store store;
    const F::Result r = Import(In(name), current, ask, store);
    Need(r.outcome == F::Outcome::REFUSED && !r.read.why.empty(),
         std::string(name) + ": refused (" + r.read.why + ")");
    Need(ask.asked == 0 && store.saves == 0 && !There(backup), std::string(name) + ": not asked, nothing written");
    unlink(backup.c_str());
  }

  // yes: the profiles there were kept, then those of the file saved
  {
    Asker ask{F::Answer::YES};
    Store store;
    const F::Result r = Import(In("theirs.txt"), current, ask, store);
    Need(r.outcome == F::Outcome::DONE, "yes: done");
    Need(store.saves == 1 && store.kept == Theirs(), "yes: the profiles of the file saved");
    Need(Bytes(backup) == current + "\n", "yes: the profiles there were kept, byte for byte");
    Need(!There(backup + ".import") && F::HasBackup(backup), "yes: one copy, nothing beside it");
  }

  // a second import: the copy is of the profiles just before it (one copy only)
  {
    Asker ask{F::Answer::YES};
    Store store;
    const std::string now = P::Serialize(Theirs());
    Put(In("mine.txt"), F::FileText(Mine()));
    const F::Result r = Import(In("mine.txt"), now, ask, store);
    Need(r.outcome == F::Outcome::DONE && Bytes(backup) == now + "\n", "a second import: the copy is the last one");
  }

  // a save that fails: nothing changed, the copy of before kept as it was
  {
    const std::string before = Bytes(backup);
    Asker ask{F::Answer::YES};
    Store store;
    store.works = false;
    const F::Result r = Import(In("theirs.txt"), "v1;Other,dv,*,*,videoscreen.hadesdvcm40=1", ask, store);
    Need(r.outcome == F::Outcome::FAILED && r.notSaved, "a save that fails: failed, and said so");
    Need(Bytes(backup) == before && !There(backup + ".import"), "a save that fails: the copy of before kept");
  }

  // a link put where the copy goes: the link is replaced, never written through
  {
    const std::string victim = In("victim.txt");
    Put(victim, "keep me\n");
    unlink(backup.c_str());
    Need(symlink(victim.c_str(), (backup + ".import").c_str()) == 0 && symlink(victim.c_str(), backup.c_str()) == 0,
         "links made where the copy goes");
    Asker ask{F::Answer::YES};
    Store store;
    const F::Result r = Import(In("theirs.txt"), current, ask, store);
    Need(r.outcome == F::Outcome::DONE && Bytes(victim) == "keep me\n", "links where the copy goes: not written through");
    struct stat st{};
    Need(lstat(backup.c_str(), &st) == 0 && S_ISREG(st.st_mode) && Bytes(backup) == current + "\n",
         "links where the copy goes: the copy is a file of its own");
    unlink(victim.c_str());
  }

  // no profiles before: an empty copy, which Undo brings back as none
  {
    unlink(backup.c_str());
    Asker ask{F::Answer::YES};
    Store store;
    const F::Result r = Import(In("theirs.txt"), "", ask, store);
    Need(r.outcome == F::Outcome::DONE && There(backup) && Bytes(backup).empty(), "none before: an empty copy");
    Asker again{F::Answer::YES};
    Store back;
    back.kept = Theirs();
    const F::Result u = F::Undo(backup, Valid, std::ref(again), std::ref(back));
    Need(u.outcome == F::Outcome::DONE && back.saves == 1 && back.kept.empty(), "none before: undone to none");
  }

  for (const char* name : {"theirs.txt", "mine.txt", "bad-value.txt", "bad-setting.txt", "bad-text.txt",
                           "theirs-link.txt", "none.txt", "bad-step.txt"})
    unlink(In(name).c_str());
  unlink(backup.c_str());
}

static void Undone()
{
  const std::string backup = In(F::BACKUP_NAME);
  const std::vector<P::Profile> mine = Mine();
  const std::string current = P::Serialize(mine);
  Put(In("theirs.txt"), F::FileText(Theirs()));
  {
    Asker none{F::Answer::YES};
    Store store;
    const F::Result r = F::Undo(backup, Valid, std::ref(none), std::ref(store));
    Need(r.outcome == F::Outcome::REFUSED && none.asked == 0 && !F::HasBackup(backup), "no copy: nothing to undo");
  }

  Asker ask{F::Answer::YES};
  Store store;
  store.kept = mine;
  Need(Import(In("theirs.txt"), current, ask, store).outcome == F::Outcome::DONE && store.kept == Theirs(),
       "imported");

  for (const F::Answer answer : {F::Answer::NO, F::Answer::CLOSED})
  {
    const std::string how = answer == F::Answer::NO ? "no" : "closed without an answer";
    Asker q{answer};
    const F::Result r = F::Undo(backup, Valid, std::ref(q), std::ref(store));
    Need(r.outcome == F::Outcome::DECLINED && q.asked == 1 && q.shown == mine,
         "undo, " + how + ": declined, asked with the profiles kept");
    Need(store.kept == Theirs() && store.saves == 1 && F::HasBackup(backup), "undo, " + how + ": nothing changed");
  }

  {
    Asker q{F::Answer::YES};
    store.works = false;
    const F::Result r = F::Undo(backup, Valid, std::ref(q), std::ref(store));
    Need(r.outcome == F::Outcome::FAILED && r.notSaved && F::HasBackup(backup),
         "undo with a save that fails: the copy kept");
    store.works = true;
  }

  {
    Asker q{F::Answer::YES};
    const F::Result r = F::Undo(backup, Valid, std::ref(q), std::ref(store));
    Need(r.outcome == F::Outcome::DONE && store.kept == mine, "undo: the profiles of before back");
    Need(P::Serialize(store.kept) == current, "undo: byte for byte");
    Need(!F::HasBackup(backup) && !There(backup), "undo: the copy let go");
  }

  // a copy that is a link, or holds a value no longer offered: refused
  {
    Need(symlink(In("theirs.txt").c_str(), backup.c_str()) == 0, "a link made where the copy is");
    Need(!F::HasBackup(backup), "a link where the copy is: no copy");
    Asker q{F::Answer::YES};
    const F::Result r = F::Undo(backup, Valid, std::ref(q), std::ref(store));
    Need(r.outcome == F::Outcome::REFUSED && r.read.refusal == F::Refusal::LINK && q.asked == 0,
         "a link where the copy is: refused");
    unlink(backup.c_str());
    Put(backup, "v1;Night,dv7,*,*,videoscreen.hadesdvexpand=9\n");
    Asker v{F::Answer::YES};
    const F::Result w = F::Undo(backup, Valid, std::ref(v), std::ref(store));
    Need(w.outcome == F::Outcome::REFUSED && w.read.refusal == F::Refusal::NOT_PROFILES && v.asked == 0,
         "a copy with a value not offered: refused");
    unlink(backup.c_str());
  }
  unlink(In("theirs.txt").c_str());
}

int main()
{
  const char* tmp = std::getenv("TMPDIR");
  std::string pattern = std::string(tmp && *tmp ? tmp : "/tmp") + "/profilesio.XXXXXX";
  if (!mkdtemp(pattern.data()))
  {
    std::printf("FAIL: no folder of its own\n");
    return 1;
  }
  g_dir = pattern;
  Names();
  Exported();
  ReadRules();
  Imported();
  Undone();
  const std::vector<std::string> left = Files();
  std::string names;
  for (const std::string& n : left)
    names += " " + n;
  Need(left.empty(), "nothing left in the folder:" + names);
  std::filesystem::remove_all(g_dir);
  if (g_failed)
  {
    std::printf("NOT ALL PASSED: %d of %d failed\n", g_failed, g_checks);
    return 1;
  }
  std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  return 0;
}
