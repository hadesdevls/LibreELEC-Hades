/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * What hades-tv can do once it has shut itself in, which is before it reads a word of anybody: each thing is tried in a
 * process of its own. Built from the program itself, with nothing of it left out.
 */
#define main hades_tv_main
#include "hades-tv.c"
#undef main

#include <fcntl.h>
#include <ifaddrs.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/ptrace.h>
#include <sys/syscall.h>
#include <sys/wait.h>

static int g_file, g_socket;
static const struct sockaddr_in HERE = {.sin_family = AF_INET, .sin_addr.s_addr = 0x0100007f};

static void t_nothing(void) {}
static void t_memory(void)
{
  char* p = malloc(4 << 20);
  memset(p, 1, 4 << 20);
  free(p);
}
static void t_say(void)
{
  if (write(g_socket, "", 0) < 0 || send(g_socket, "a", 1, MSG_NOSIGNAL) != 1 || clock_ms() == 0)
    _exit(9);
}
static void t_wait(void)
{
  struct pollfd one = {.fd = g_socket, .events = POLLIN};
  char byte;
  poll(&one, 1, 1);
  recv(g_socket, &byte, 1, MSG_DONTWAIT);
}
static void t_find(void)
{
  struct ifaddrs* all;
  const struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(9), .sin_addr = HERE.sin_addr};
  const int fd = socket(AF_INET, SOCK_DGRAM, 0);
  if (getifaddrs(&all) != 0 || fd < 0 || sendto(fd, "a", 1, MSG_NOSIGNAL, (const struct sockaddr*)&to, sizeof to) != 1)
    _exit(9);
  freeifaddrs(all);
}
static void t_connect(void)
{
  struct sockaddr_in to = HERE;
  to.sin_port = htons(9);
  const int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
  if (fd < 0 || (connect(fd, (const struct sockaddr*)&to, sizeof to) != 0 && errno != EINPROGRESS && errno != ECONNREFUSED))
    _exit(9);
}
/* all that TLS needs before it has a connection, with its tables and its chance */
static void t_tls(void)
{
  unsigned char bytes[32];
  SSL_CTX* c = SSL_CTX_new(TLS_client_method());
  SSL* s = c ? SSL_new(c) : NULL;
  if (!s || RAND_bytes(bytes, sizeof bytes) != 1)
    _exit(9);
  SSL_free(s);
  SSL_CTX_free(c);
}
static void t_open(void) { open("/etc/passwd", O_RDONLY); }
static void t_write(void) { syscall(SYS_openat, AT_FDCWD, "/tmp/hades-tv-escape", O_CREAT | O_WRONLY, 0600); }
static void t_unix(void) { socket(AF_UNIX, SOCK_STREAM, 0); }
static void t_six(void) { socket(AF_INET6, SOCK_STREAM, 0); }
static void t_raw(void) { socket(AF_PACKET, SOCK_RAW, 0); }
static void t_listen(void) { listen(g_socket, 1); }
static void t_message(void)
{
  struct msghdr m = {0};
  sendmsg(g_socket, &m, 0);
}
static void t_run(void) { execl("/no/such/program", "program", NULL); }
static void t_fork(void)
{
  if (syscall(SYS_clone, SIGCHLD, 0, 0, 0, 0) == 0)
    _exit(0);
}
static void t_code(void) { mmap(NULL, 4096, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); }
static void t_turned(void)
{
  void* p = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  mprotect(p, 4096, PROT_READ | PROT_EXEC);
}
static void t_file_memory(void) { mmap(NULL, 4096, PROT_READ, MAP_PRIVATE, g_file, 0); }
static void t_ioctl(void) { ioctl(g_file, 0x5412 /* TIOCSTI */, "x"); }
static void t_trace(void) { ptrace(PTRACE_TRACEME, 0, 0, 0); }
static void t_kill(void) { kill(getppid(), 0); }
static void t_ring(void) { syscall(SYS_io_uring_setup, 1, NULL); }
static void t_namespace(void) { syscall(SYS_unshare, CLONE_NEWUSER); }
static void t_names(void) { syscall(SYS_prctl, PR_SET_DUMPABLE, 1, 0, 0, 0); }

static const struct
{
  const char* what;
  void (*it)(void);
  bool may;
} TRIES[] = {
    {"nothing at all", t_nothing, true},
    {"take and give back memory", t_memory, true},
    {"write to the player, and to the one that it has", t_say, true},
    {"wait, and read", t_wait, true},
    {"the addresses of this PC, and a question to all", t_find, true},
    {"connect to a television", t_connect, true},
    {"what TLS needs", t_tls, true},
    {"open a file", t_open, false},
    {"make a file", t_write, false},
    {"a socket of this system", t_unix, false},
    {"one of IPv6", t_six, false},
    {"one that sees all that passes", t_raw, false},
    {"be who others connect to", t_listen, false},
    {"send a file", t_message, false},
    {"run a program", t_run, false},
    {"another process", t_fork, false},
    {"memory to run", t_code, false},
    {"memory turned into memory to run", t_turned, false},
    {"a file as memory", t_file_memory, false},
    {"write in a terminal", t_ioctl, false},
    {"look into a process", t_trace, false},
    {"a signal to another", t_kill, false},
    {"io_uring", t_ring, false},
    {"a namespace", t_namespace, false},
    {"undo what it did not allow itself", t_names, false},
};

int main(void)
{
  int bad = 0, all = 0, pair[2];
  unsigned char byte;
  setvbuf(stdout, NULL, _IONBF, 0);
  g_file = open("/dev/null", O_RDWR);
  /* (as main() does it, before it shuts itself in) */
  if (OPENSSL_init_ssl(OPENSSL_INIT_NO_LOAD_CONFIG, NULL) != 1 || RAND_bytes(&byte, 1) != 1)
    return 2;
  for (size_t i = 0; i < sizeof TRIES / sizeof *TRIES; ++i)
  {
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != 0)
      return 2;
    g_socket = pair[0];
    const pid_t child = fork();
    if (child == 0)
    {
      prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
      prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
      if (!shut_in())
        _exit(8);
      TRIES[i].it();
      _exit(0);
    }
    int how = 0;
    waitpid(child, &how, 0);
    close(pair[0]);
    close(pair[1]);
    const bool killed = WIFSIGNALED(how) && WTERMSIG(how) == SIGSYS;
    const bool went = WIFEXITED(how) && WEXITSTATUS(how) == 0;
    const bool good = TRIES[i].may ? went : killed;
    printf("%s: %s: %s\n", good ? "ok" : "FAIL", TRIES[i].what, killed ? "killed" : went ? "done" : "something else");
    bad += !good;
    ++all;
  }
  printf("%s: %d failed of %d checks\n", bad ? "FAILED" : "PASSED", bad, all);
  return bad != 0;
}
