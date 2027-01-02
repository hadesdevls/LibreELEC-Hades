// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
//
// steps.h: every step that changes the disk, counted, so that a test stops at any of them as a power cut does, or makes it
// fail. The linker puts them in the place of those of the C library (STEPS in run-kodi-host.sh); the rest of a program
// that is linked with them goes on as always while nothing is asked of them. Included by one file of the test.

#pragma once

#include <cerrno>
#include <cstdarg>
#include <functional>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define STEP_LIST(X)                                                                                                     \
  X(rename, (const char* a, const char* b), (a, b), std::string(a) + " " + b)                                            \
  X(link, (const char* a, const char* b), (a, b), std::string(a) + " " + b)                                              \
  X(unlink, (const char* a), (a), a)                                                                                     \
  X(ftruncate, (int a, off_t b), (a, b), std::to_string(a))                                                              \
  X(fchown, (int a, uid_t b, gid_t c), (a, b, c), std::to_string(a))                                                     \
  X(fchmod, (int a, mode_t b), (a, b), std::to_string(a))                                                                \
  X(fallocate, (int a, int b, off_t c, off_t d), (a, b, c, d), std::to_string(a))

namespace steps
{
inline bool g_on = false;
inline int g_stop_at = -1; //!< the program ends before this one
inline int g_fail_at = -1, g_error = 0; //!< this one fails
inline int g_written = 0;
inline std::vector<std::string> g_done;

//! \return whether the step is made to fail
inline bool Step(const char* name, const std::string& of)
{
  if (!g_on)
    return false;
  const int n = static_cast<int>(g_done.size());
  if (n == g_stop_at)
    _exit(9);
  g_done.push_back(std::string(name) + " " + of);
  if (n != g_fail_at)
    return false;
  errno = g_error;
  return true;
}

//! What is done by \a run, watched
inline void Watch(const std::function<void()>& run)
{
  g_done.clear();
  g_written = 0;
  g_on = true;
  run();
  g_on = false;
  g_stop_at = g_fail_at = -1;
}

/*!
 * \a run stopped before each of its steps in turn, from \a before each time; \a after sees what is left
 * \return how many steps it has
 */
inline int StopAtEach(const std::function<void()>& before, const std::function<void()>& run, const std::function<void(int)>& after)
{
  for (int at = 0;; ++at)
  {
    before();
    const pid_t child = fork();
    if (child == 0)
    {
      g_stop_at = at;
      Watch(run);
      _exit(0);
    }
    int status = 0;
    waitpid(child, &status, 0);
    after(at);
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
      return at;
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 9)
      return -1;
  }
}
} // namespace steps

extern "C"
{
#define STEP(NAME, TAKES, GIVES, OF)                                                                                     \
  int __real_##NAME TAKES;                                                                                               \
  int __wrap_##NAME TAKES                                                                                                \
  {                                                                                                                      \
    return steps::Step(#NAME, OF) ? -1 : __real_##NAME GIVES;                                                            \
  }
  STEP_LIST(STEP)
#undef STEP

  // (what a test sees after is the same without waiting for the disk, hundreds of times)
  int __wrap_fsync(int fd)
  {
    return steps::Step("fsync", std::to_string(fd)) ? -1 : 0;
  }

  ssize_t __real_pwrite(int, const void*, size_t, off_t);
  ssize_t __wrap_pwrite(int fd, const void* text, size_t size, off_t at)
  {
    // (the half of it is there when the power goes)
    if (steps::g_on && static_cast<int>(steps::g_done.size()) == steps::g_stop_at)
      __real_pwrite(fd, text, size / 2, at);
    if (steps::Step("pwrite", std::to_string(fd)))
      return -1;
    steps::g_written += steps::g_on ? static_cast<int>(size) : 0;
    return __real_pwrite(fd, text, size, at);
  }

  int __real_open(const char*, int, ...);
  int __wrap_open(const char* path, int how, ...)
  {
    mode_t mode = 0;
    if (how & O_CREAT)
    {
      va_list all;
      va_start(all, how);
      mode = va_arg(all, mode_t);
      va_end(all);
      if (steps::Step("create", path))
        return -1;
    }
    return __real_open(path, how, mode);
  }
}
