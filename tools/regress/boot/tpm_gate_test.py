#!/usr/bin/python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# The TPM of the computer, for the init alone (security/hades/tpm.c, as linux-9846 of the tree has it), compiled for the
# host with stand-ins for what it uses of the kernel, and with two drivers of the test: they look for a TPM only when the
# init says so and never in the write itself, and what the init closes is closed from that moment, whatever a driver is
# doing, until a restart. What the drivers of the TPM do with it is tried with the kernel, in a virtual machine.
#
# usage: tpm_gate_test.py PATCH-OF-THE-KERNEL WORK [MUTATION...]
import os
import re
import subprocess
import sys

PATCH, W = sys.argv[1:3]
ONLY = sys.argv[3:]

STUBS = r'''
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
typedef uint32_t u32;
#define __user
#define __init
#define __exit
#define HZ 100
#define ARRAY_SIZE(a) (sizeof(a) / sizeof(*(a)))
#define WARN_ON(x) (x)
#define pr_warn(...) ((void)0)
#define pr_info(...) ((void)0)
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x, v) ((x) = (v))
#define smp_load_acquire(p) (*(p))
#define smp_store_release(p, v) (*(p) = (v))
#define time_after(a, b) ((long)((b) - (a)) < 0)
#define DEFINE_MUTEX(m) int m
#define mutex_lock(m) do { if ((*(m))++) bad("a lock is taken twice"); } while (0)
#define mutex_unlock(m) do { if (--(*(m))) bad("a lock that is not held is let go"); } while (0)
#define CAP_SYS_ADMIN 21
#define scnprintf snprintf
#define device_initcall(fn) static __attribute__((constructor)) void ctor_##fn(void) { fn(); }
struct dentry { int x; };
struct file { int x; };
struct work_struct { void (*fn)(struct work_struct *); int queued; };
#define DECLARE_WORK(n, f) struct work_struct n = { f, 0 }
struct file_operations { ssize_t (*write)(struct file *, const char *, size_t, loff_t *);
	ssize_t (*read)(struct file *, char *, size_t, loff_t *); void *llseek; };
#define generic_file_llseek NULL
#define IS_ERR(p) ((p) == NULL)
static unsigned long jiffies = 1000;
static bool cap = true, sealed;
static const char *now = "";
static void bad(const char *what) { printf("BAD %s: %s\n", now, what); fflush(stdout); _exit(1); }
#define CHECK(x, what) do { if (!(x)) bad(what); } while (0)
static bool capable(int c) { return cap; }
static bool hades_sealed(void) { return sealed; }
static int system_dfl_wq;
static int queued;
static void queue_work(int wq, struct work_struct *w) { if (!w->queued) { w->queued = 1; queued++; } }
static size_t copy_from_user(void *d, const void *s, size_t n) { memcpy(d, s, n); return 0; }
static ssize_t simple_read_from_buffer(char *to, size_t n, loff_t *p, const char *from, size_t have)
{ if (n > have) n = have; memcpy(to, from, n); return n; }
static bool sysfs_streq(const char *a, const char *b)
{ size_t n = strlen(b); return !strncmp(a, b, n) && (!a[n] || (a[n] == '\n' && !a[n + 1])); }
static struct dentry *securityfs_create_file(const char *n, int mode, struct dentry *d, void *x, const struct file_operations *f)
{ static struct dentry e; CHECK(!strcmp(n, "tpm") && mode == 0600, "its file is only root's"); return &e; }
'''

CASES = r'''
/* two drivers: the first one as those of the kernel are told (hades_tpm_module_init), the second one by hand */
static char did[64];
static int fails_a, close_in_a;
static int start_a(void) { strcat(did, "+a"); if (close_in_a) hades_tpm_close(); return fails_a ? -ENODEV : 0; }
static void stop_a(void) { strcat(did, "-a"); }
static int start_b(void) { strcat(did, "+b"); return 0; }
static void stop_b(void) { strcat(did, "-b"); }
hades_tpm_module_init(start_a, stop_a);
static const struct hades_tpm_driver b = { .start = start_b, .stop = stop_b };

static ssize_t say(const char *w) { return tpm_ops.write(NULL, w, strlen(w), NULL); }
static const char *state(void)
{ static char t[16]; loff_t p = 0; ssize_t n = tpm_ops.read(NULL, t, sizeof(t) - 1, &p); t[n] = 0; return t; }
static void work(void) { if (tpm_work.queued) { tpm_work.queued = 0; tpm_work.fn(&tpm_work); } }

static void never(void)
{
	CHECK(!strcmp(state(), "waiting\n") && !*did, "a start that does not ask for it: no driver looks for a TPM");
	CHECK(say("close\n") == 6 && !strcmp(state(), "closed\n") && !queued && !*did, "closed without having been opened: nothing is started for it");
	CHECK(say("open\n") == -EPERM && !queued, "and it is not opened after");
	CHECK(hades_tpm_refused(0x17e), "nor is a command sent");
}
static void once(void)
{
	CHECK(say("open\n") == 5 && !strcmp(state(), "opening\n") && !*did, "opened: the write does not wait for a driver");
	CHECK(say("open") == -EBUSY && queued == 1, "asked for once");
	work();
	CHECK(!strcmp(state(), "open\n") && !strcmp(did, "+a+b"), "the drivers look for a TPM");
	CHECK(say("open") == -EBUSY, "it is open already");
	CHECK(!hades_tpm_refused(0x15e) && !hades_tpm_refused(0x182), "what the init needs is sent");
	CHECK(hades_tpm_refused(0x126) && hades_tpm_refused(0x129) && hades_tpm_refused(0x120) && hades_tpm_refused(0x12a) && hades_tpm_refused(0x139),
	      "what clears it, changes a password, or stays in it, is not");
	CHECK(!hades_tpm_given_up(), "a command that takes long is waited for while it is open");
	CHECK(say("close") == 5 && !strcmp(state(), "closing\n"), "closed");
	CHECK(hades_tpm_refused(0x15e) && hades_tpm_refused(0x17e) && hades_tpm_closed(), "from the moment that the write returns nothing is sent");
	CHECK(!hades_tpm_given_up(), "a command that was on its way has a moment");
	jiffies += 2 * HZ + 1;
	CHECK(hades_tpm_given_up(), "and only a moment");
	work();
	CHECK(!strcmp(state(), "closed\n") && !strcmp(did, "+a+b-b-a"), "the drivers go, the last one first");
	queued = 0;
	CHECK(say("close") == 5 && !queued && say("open") == -EPERM && !queued && !strcmp(state(), "closed\n"), "and it stays closed");
}
static void early(void)
{
	say("open"); say("close"); work(); work();
	CHECK(!*did && !strcmp(state(), "closed\n"), "closed before the drivers began: none of them does");
}
static void within(void)
{
	close_in_a = 1; say("open"); work(); work();
	CHECK(!strcmp(did, "+a-a") && !strcmp(state(), "closed\n"), "closed while the first one looks: the second one does not, and the first one goes");
}
static void without(void)
{
	fails_a = 1; say("open"); work(); say("close"); work();
	CHECK(!strcmp(did, "+a+b-b"), "a driver that did not start is not stopped");
}
static void sealed_first(void)
{
	sealed = true;
	CHECK(say("open") == -EPERM && !queued && !*did, "a start that is sealed does not open it");
}
static void who(void)
{
	cap = false;
	CHECK(say("open") == -EPERM && say("close") == -EPERM && !strcmp(state(), "waiting\n"), "only root asks");
	cap = true;
	CHECK(say("opened") == -EINVAL && say("") == -EINVAL && say("open the TPM of it") == -EINVAL && !queued, "only its two words");
	CHECK(hades_tpm_later(&b) == 0 && hades_tpm_later(&b) == 0 && hades_tpm_later(&b) == -ENOSPC, "no more drivers than it has room for");
}
int main(void)
{
	static const struct { const char *name; void (*fn)(void); } all[] = {
		{ "never opened", never }, { "opened and closed", once }, { "closed at once", early }, { "closed within a driver", within },
		{ "a driver that fails", without }, { "sealed", sealed_first }, { "who and what", who } };
	int i, st, failed = 0;

	CHECK(ndrivers == 1, "a driver of the kernel is told, and not started, as the kernel starts");
	hades_tpm_later(&b);
	hades_tpm_securityfs(NULL);
	for (i = 0; i < (int)ARRAY_SIZE(all); i++) {
		now = all[i].name;
		fflush(stdout);
		if (!fork()) { all[i].fn(); printf("ok:   %s\n", now); fflush(stdout); _exit(0); }
		wait(&st);
		failed += st != 0;
	}
	return failed != 0;
}
'''

MUTANTS = [
    ('G1', 'a command is sent after the close', 'smp_store_release(&closed, true);', 'closed_at = jiffies;'),
    ('G2', 'any command is sent', '\t\tordinal);\n\treturn true;', '\t\tordinal);\n\treturn false;'),
    ('G3', 'it is opened again', 'if (hades_tpm_closed() || hades_sealed()) {', 'if (hades_sealed()) {'),
    ('G4', 'it is opened in a start that is sealed', 'if (hades_tpm_closed() || hades_sealed()) {', 'if (hades_tpm_closed()) {'),
    ('G5', 'the drivers go on looking once it is closed', 'i < ndrivers && !hades_tpm_closed(); i++', 'i < ndrivers; i++'),
    ('G6', 'a driver that did not start is stopped', '\t\t\tif (started[i])\n', ''),
    ('G7', 'anybody asks', 'if (!capable(CAP_SYS_ADMIN))', 'if (0)'),
    ('G8', 'a command on its way is given up at once', 'return hades_tpm_closed() && time_after(jiffies, READ_ONCE(closed_at) + GIVE_UP);',
     'return hades_tpm_closed();'),
    ('G9', 'the drivers stay', '\t\t\t\tdrivers[i]->stop();', '\t\t\t\t;'),
    ('G10', 'the write waits for the drivers', '\t\tqueue_work(system_dfl_wq, &tpm_work);\n\t}\n\tmutex_unlock(&tpm_mutex);\n\treturn err;',
     '\t\tmutex_unlock(&tpm_mutex); tpm_work.fn(&tpm_work); return 0;\n\t}\n\tmutex_unlock(&tpm_mutex);\n\treturn err;'),
    ('G11', 'a driver starts with the kernel', 'return hades_tpm_later(&__hades_tpm_driver);', 'return hades_tpm_later(&__hades_tpm_driver) ?: start_a();'),
]


def of_patch(path):
    """a new file as the patch has it"""
    text = open(PATCH, encoding='utf-8').read()
    m = re.search(r'^\+\+\+ b/%s\n@@ [^\n]*\n((?:\+[^\n]*\n)+)' % re.escape(path), text, re.M)
    if not m:
        sys.exit('no %s in %s' % (path, PATCH))
    return re.sub(r'(?m)^\+', '', m[1])


def run(source, name):
    c, exe = '%s/%s.c' % (W, name), '%s/%s' % (W, name)
    with open(c, 'w', encoding='utf-8') as f:
        f.write(source)
    r = subprocess.run(['gcc', '-O1', '-g', '-Wall', '-Wno-unused-function', '-Wno-unused-variable', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-DCONFIG_SECURITY_HADES_TPM', '-o', exe, c], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode:
        return None, r.stdout
    r = subprocess.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=60)
    return r.returncode == 0, r.stdout


def main():
    os.makedirs(W, exist_ok=True)
    strip = lambda s: re.sub(r'(?m)^#include <.*\n|^#define pr_fmt.*\n', '', s)
    text = STUBS + strip(of_patch('include/linux/hades_tpm.h')) + strip(of_patch('security/hades/tpm.c')) + CASES
    failed = []
    if not ONLY:
        good, said = run(text, 'gate')
        print(said, end='')
        if not good:
            failed.append('the gate')
    for name, what, old, new in MUTANTS:
        if ONLY and name not in ONLY:
            continue
        good, said = run(text.replace(old, new), name) if text.count(old) == 1 else (None, 'it does not apply (%d)' % text.count(old))
        if good is False:
            print('mutation %s caught (%s): %s' % (name, what, (re.findall(r'^BAD (.*)', said, re.M) or ['?'])[0]))
        else:
            print('MUTATION %s %s: %s' % (name, 'was not caught' if good else 'is not one', what if good else said[-600:]))
            failed.append(name)
    print('ALL PASSED' if not failed else 'FAILED: ' + ', '.join(failed))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
