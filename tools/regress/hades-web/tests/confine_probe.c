/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * The porter of the page for a phone (hades-web.c), taken over: once it is confined, and before it answers anybody, it
 * does what somebody who took it would try (PROBE, one each time). Built with the filter of the product. It has to be
 * killed by the kernel at the first of them; "REACHED" on its standard error says that it was not.
 */
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/io_uring.h>
#include <microhttpd.h>
#include <netinet/in.h>
#include <sched.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ptrace.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <unistd.h>

static void probe(void);
#define MHD_run(daemon) (probe(), MHD_run(daemon))
#include HADES_WEB_C

static void probe(void)
{
  static bool done;
  const char* what = getenv("PROBE");
  if (done || !what || strcmp(what, "none") == 0)
    return;
  done = true;
  struct sockaddr_in there = {.sin_family = AF_INET, .sin_port = htons(80), .sin_addr.s_addr = htonl(0x01010101)};
  /* (a program that there is not: the call has to end it, and not what a new program would do later) */
  char* const args[] = {"/no-program", NULL};
  void* memory = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#define TRY(name, call) \
  if (strcmp(what, name) == 0) \
    (void)!(call);
  TRY("open", open("/storage/.kodi/userdata/passwords.xml", O_RDONLY))
  TRY("open-syscall", syscall(SYS_open, "/etc/passwd", O_RDONLY))
  TRY("openat2", syscall(SYS_openat2, AT_FDCWD, "/etc/passwd", NULL, 0))
  TRY("readlink", readlink("/proc/self/exe", memory, 100))
  TRY("stat", syscall(SYS_newfstatat, AT_FDCWD, "/storage", memory, 0))
  TRY("tcp", socket(AF_INET, SOCK_STREAM, 0))
  TRY("udp", socket(AF_INET, SOCK_DGRAM, 0))
  TRY("unix", socket(AF_UNIX, SOCK_STREAM, 0))
  TRY("pair", socketpair(AF_UNIX, SOCK_STREAM, 0, memory))
  TRY("connect", connect(3, (struct sockaddr*)&there, sizeof there))
  TRY("bind", bind(3, (struct sockaddr*)&there, sizeof there))
  TRY("listen", listen(3, 5))
  TRY("exec", execve("/no-program", args, NULL))
  TRY("execveat", syscall(SYS_execveat, AT_FDCWD, "/no-program", args, NULL, 0))
  TRY("fork", syscall(SYS_fork))
  TRY("clone", syscall(SYS_clone, SIGCHLD, 0, 0, 0, 0))
  TRY("clone3", syscall(SYS_clone3, memory, 88))
  TRY("unshare", unshare(CLONE_NEWUSER))
  TRY("ptrace", ptrace(PTRACE_TRACEME, 0, 0, 0))
  TRY("kill", kill(getppid(), 0))
  TRY("run-new-memory", mmap(NULL, 4096, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) == MAP_FAILED)
  TRY("run-old-memory", mprotect(memory, 4096, PROT_READ | PROT_EXEC))
  TRY("map-file", mmap(NULL, 4096, PROT_READ, MAP_PRIVATE, 3, 0) == MAP_FAILED)
  TRY("memfd", syscall(SYS_memfd_create, "x", 0))
  TRY("io_uring", syscall(SYS_io_uring_setup, 8, memory))
  TRY("bpf", syscall(SYS_bpf, 0, memory, 48))
  TRY("dup", dup(3))
  TRY("prctl", prctl(PR_SET_DUMPABLE, 1, 0, 0, 0))
  TRY("lock-file", fcntl(3, F_SETLK, memory))
  say("REACHED %s", what);
  _exit(0);
}
