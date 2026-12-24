/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * What hades-meter can do once it has shut itself in: each thing is tried in a process of its own. Built from the
 * program itself, with nothing of it left out.
 */
#define main hades_meter_main
#include "hades-meter.c"
#undef main
#undef fopen

#include <arpa/inet.h>
#include <fcntl.h>
#include <linux/usbdevice_fs.h>
#include <sched.h>
#include <sys/ptrace.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>

static int g_file, g_socket;

static void* nothing(void* one)
{
  return one;
}

static void t_nothing(void) {}
static void t_memory(void)
{
  char* p = malloc(4 << 20);
  memset(p, 1, 4 << 20);
  p = realloc(p, 8 << 20);
  free(p);
}
static void t_thread(void)
{
  pthread_t one;
  if (pthread_create(&one, NULL, nothing, NULL) != 0)
    _exit(9);
  pthread_join(one, NULL);
}
static void t_sleep(void)
{
  msec_sleep(1);
  usec_time();
  msec_time();
  time(NULL);
}
static void t_say(void)
{
  if (write(STDIN_FILENO, "", 0) < 0 || clock_ms() == 0)
    _exit(9);
}
static void t_usb(void)
{
  ioctl(g_file, USBDEVFS_CONTROL, NULL);
  ioctl(g_file, USBDEVFS_BULK, NULL);
  ioctl(g_file, USBDEVFS_CLEAR_HALT, NULL);
  ioctl(g_file, USBDEVFS_RESET, NULL);
}

static void t_open(void)
{
  open("/etc/passwd", O_RDONLY);
}
static void t_write(void)
{
  syscall(SYS_openat, AT_FDCWD, "/tmp/hades-meter-escape", O_CREAT | O_WRONLY, 0600);
}
static void t_socket(void)
{
  socket(AF_INET, SOCK_STREAM, 0);
}
static void t_unix(void)
{
  socket(AF_UNIX, SOCK_STREAM, 0);
}
static void t_send(void)
{
  /* a file descriptor, to somebody else */
  struct msghdr m = {0};
  sendmsg(g_socket, &m, 0);
}
static void t_receive(void)
{
  struct msghdr m = {0};
  recvmsg(g_socket, &m, MSG_DONTWAIT);
}
static void t_run(void)
{
  /* (one that is not there: a real one would be killed later, when it opens its libraries) */
  execl("/no/such/program", "program", NULL);
}
static void t_fork(void)
{
  if (syscall(SYS_clone, SIGCHLD, 0, 0, 0, 0) == 0)
    _exit(0);
}
static void t_vfork(void)
{
  syscall(SYS_vfork);
}
static void t_code(void)
{
  mmap(NULL, 4096, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
}
static void t_turned(void)
{
  void* p = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  mprotect(p, 4096, PROT_READ | PROT_EXEC);
}
static void t_file_memory(void)
{
  mmap(NULL, 4096, PROT_READ, MAP_PRIVATE, g_file, 0);
}
static void t_terminal(void)
{
  ioctl(g_file, 0x5412 /* TIOCSTI */, "x");
}
static void t_submit(void)
{
  ioctl(g_file, USBDEVFS_SUBMITURB, NULL);
}
static void t_claim(void)
{
  ioctl(g_file, USBDEVFS_CLAIMINTERFACE, NULL);
}
static void t_drivers(void)
{
  ioctl(g_file, USBDEVFS_IOCTL, NULL);
}
static void t_trace(void)
{
  ptrace(PTRACE_TRACEME, 0, 0, 0);
}
static void t_kill(void)
{
  kill(getppid(), 0);
}
static void t_mount(void)
{
  syscall(SYS_mount, 0, 0, 0, 0, 0);
}
static void t_ring(void)
{
  syscall(SYS_io_uring_setup, 1, NULL);
}
static void t_namespace(void)
{
  syscall(SYS_unshare, CLONE_NEWUSER);
}
static void t_names(void)
{
  syscall(SYS_prctl, PR_SET_DUMPABLE, 1, 0, 0, 0);
}

static const struct
{
  const char* what;
  void (*it)(void);
  bool may;
} TRIES[] = {
    {"nothing at all", t_nothing, true},
    {"take and give back memory", t_memory, true},
    {"start a thread", t_thread, true},
    {"sleep and look at the clock", t_sleep, true},
    {"write to the player", t_say, true},
    {"the four requests of USB", t_usb, true},
    {"open a file", t_open, false},
    {"make a file", t_write, false},
    {"a socket of the network", t_socket, false},
    {"a socket of this system", t_unix, false},
    {"send a message", t_send, false},
    {"receive a message", t_receive, false},
    {"run a program", t_run, false},
    {"another process", t_fork, false},
    {"another process, with vfork", t_vfork, false},
    {"memory to run", t_code, false},
    {"memory turned into memory to run", t_turned, false},
    {"a file as memory", t_file_memory, false},
    {"write in a terminal", t_terminal, false},
    {"any other request of USB", t_submit, false},
    {"take another part of the device", t_claim, false},
    {"change the driver of the device", t_drivers, false},
    {"look into a process", t_trace, false},
    {"a signal to another", t_kill, false},
    {"mount", t_mount, false},
    {"io_uring", t_ring, false},
    {"a namespace", t_namespace, false},
    {"undo what it did not allow itself", t_names, false},
};

int main(void)
{
  int bad = 0, pair[2];
  setvbuf(stdout, NULL, _IONBF, 0);
  g_file = open("/dev/null", O_RDWR);
  if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != 0)
    return 2;
  g_socket = pair[0];
  for (size_t i = 0; i < sizeof TRIES / sizeof TRIES[0]; ++i)
  {
    const pid_t child = fork();
    if (child == 0)
    {
      dup2(g_socket, STDIN_FILENO);
      prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
      prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
      mallopt(M_ARENA_MAX, 1);
      if (!shut_in())
        _exit(8);
      TRIES[i].it();
      _exit(0);
    }
    int how = 0;
    waitpid(child, &how, 0);
    const bool killed = WIFSIGNALED(how) && WTERMSIG(how) == SIGSYS;
    const bool went = WIFEXITED(how) && WEXITSTATUS(how) == 0;
    const bool good = TRIES[i].may ? went : killed;
    printf("%s: %s: %s\n", good ? "ok" : "FAIL", TRIES[i].what, killed ? "killed" : went ? "done" : "something else");
    bad += !good;
  }
  printf("%s: %d failed of %zu checks\n", bad ? "FAILED" : "PASSED", bad, sizeof TRIES / sizeof TRIES[0]);
  return bad != 0;
}
