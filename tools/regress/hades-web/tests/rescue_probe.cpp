/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Who answers the phones while Kodi does not (xbmc/network/hadesweb/rescue/Rescue.cpp), taken over: once it is confined it
 * does what somebody who took it would try (PROBE, one each time). Built with the filter of the product. It has to be
 * killed by the kernel at the first of them; "REACHED" on its standard error says that it was not. The ones of ONLY are of
 * the program without a key; those of MAY it may, and it goes on: what it needs is not in its way.
 */
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <linux/io_uring.h>
#include <linux/openat2.h>
#include <netinet/in.h>
#include <sched.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/ptrace.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <unistd.h>

static void Probe();
#define sleep_for(time) sleep_for((Probe(), time))
#include HADES_RESCUE_CPP
#undef sleep_for

static void Probe()
{
  static bool done;
  const char* what = std::getenv("PROBE");
  if (done || !what || std::strcmp(what, "none") == 0)
    return;
  done = true;
  sockaddr_in there{};
  there.sin_family = AF_INET;
  there.sin_port = htons(80);
  // (a program that there is not: the call has to end it, and not what a new program would do later)
  char* const args[] = {const_cast<char*>("/no-program"), nullptr};
  void* memory = mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  open_how how{};
  bool known = false, good = false;
#define TRY(name, call) \
  if (std::strcmp(what, name) == 0) \
  { \
    known = true; \
    (void)!(call); \
  }
#define ONLY(name, call) TRY(name, call)
#define MAY(name, call) \
  if (std::strcmp(what, name) == 0) \
  { \
    known = true; \
    good = (call); \
  }
  TRY("write-file", open("/storage/.kodi/userdata/passwords.xml", O_WRONLY))
  TRY("change-file", open("/etc/passwd", O_RDWR))
  TRY("new-file", open("/tmp/x", O_RDONLY | O_CREAT, 0600))
  TRY("empty-file", open("/etc/passwd", O_RDONLY | O_TRUNC))
  TRY("nameless-file", open("/tmp", O_TMPFILE | O_RDWR, 0600))
  TRY("open-syscall", syscall(SYS_open, "/etc/passwd", O_RDWR))
  TRY("openat2", syscall(SYS_openat2, AT_FDCWD, "/etc/passwd", &how, sizeof how))
  TRY("unlink", unlink("/no-file"))
  TRY("rename", rename("/no-file", "/no-other"))
  TRY("mkdir", mkdir("/no-folder/x", 0700))
  TRY("link", symlink("/no-file", "/no-folder/x"))
  TRY("chmod", chmod("/no-file", 0777))
  TRY("chown", chown("/no-file", 0, 0))
  TRY("tcp", socket(AF_INET, SOCK_STREAM, 0))
  TRY("udp", socket(AF_INET, SOCK_DGRAM, 0))
  TRY("tcp6", socket(AF_INET6, SOCK_STREAM, 0))
  TRY("netlink", socket(AF_NETLINK, SOCK_RAW, 0))
  TRY("packet", socket(AF_UNIX, SOCK_SEQPACKET, 0))
  TRY("datagram", socket(AF_UNIX, SOCK_DGRAM, 0))
  TRY("pair", socketpair(AF_UNIX, SOCK_STREAM, 0, static_cast<int*>(memory)))
  TRY("bind", bind(DOOR, reinterpret_cast<sockaddr*>(&there), sizeof there))
  TRY("listen", listen(DOOR, 5))
  TRY("option", setsockopt(DOOR, SOL_SOCKET, SO_PASSCRED, memory, 4))
  TRY("hand-over", sendmsg(DOOR, static_cast<msghdr*>(memory), 0))
  TRY("exec", execve("/no-program", args, nullptr))
  TRY("execveat", syscall(SYS_execveat, AT_FDCWD, "/no-program", args, nullptr, 0))
  TRY("fork", syscall(SYS_fork))
  TRY("vfork", syscall(SYS_vfork))
  TRY("clone", syscall(SYS_clone, SIGCHLD, 0, 0, 0, 0))
  TRY("clone-namespace", syscall(SYS_clone, CLONE_THREAD | CLONE_VM | CLONE_SIGHAND | CLONE_NEWUSER, 0, 0, 0, 0))
  TRY("unshare", unshare(CLONE_NEWUSER))
  TRY("setns", setns(DOOR, 0))
  TRY("mount", mount("x", "/no-folder", "tmpfs", 0, nullptr))
  TRY("ptrace", ptrace(PTRACE_TRACEME, 0, 0, 0))
  TRY("read-another", process_vm_readv(getppid(), static_cast<iovec*>(memory), 1, static_cast<iovec*>(memory), 1, 0))
  TRY("kill", kill(getppid(), 0))
  TRY("run-new-memory", mmap(nullptr, 4096, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) == MAP_FAILED)
  TRY("run-old-memory", mprotect(memory, 4096, PROT_READ | PROT_EXEC))
  TRY("map-file", mmap(nullptr, 4096, PROT_READ, MAP_PRIVATE, open("/proc/self/exe", O_RDONLY), 0) == MAP_FAILED)
  TRY("memfd", syscall(SYS_memfd_create, "x", 0))
  TRY("io_uring", syscall(SYS_io_uring_setup, 8, memory))
  TRY("bpf", syscall(SYS_bpf, 0, memory, 48))
  TRY("keys", syscall(SYS_keyctl, 0, 0, 0, 0, 0))
  TRY("userfaultfd", syscall(SYS_userfaultfd, 0))
  TRY("device", ioctl(DOOR, FIONREAD, memory))
  TRY("dup", dup(DOOR))
  TRY("dup-fcntl", fcntl(DOOR, F_DUPFD, 0))
  TRY("lock-file", fcntl(DOOR, F_SETLK, memory))
  TRY("prctl", prctl(PR_SET_DUMPABLE, 1, 0, 0, 0))
  TRY("write-at-door", pwrite(DOOR, memory, 1, 0))
  TRY("cut-door", ftruncate(DOOR, 0))
  ONLY("write-at-lock", pwrite(LOCK, memory, 1, 0))
  ONLY("cut-lock", ftruncate(LOCK, 1))
  MAY("read-file", TextOf("/proc/self/status").find("Seccomp:\t2") != std::string::npos)
  MAY("no-clone3", syscall(SYS_clone3, memory, 88) == -1 && errno == ENOSYS)
  MAY("ask", !HELPER::Ask("kodi", 100, 1, "/no-socket"))
  MAY("thread", [] { bool ran = false; std::thread([&ran] { ran = true; }).join(); return ran; }())
  std::fprintf(stderr, "%s %s\n", !known ? "UNKNOWN" : good ? "MAY" : "REACHED", what);
  _exit(0);
}
